#include "vcam-identity.hpp"

#include <windows.h>

#include <cwchar>
#include <cwctype>

#include "vcam-identity-brand.h"

#include "virtualcam-serial.h"

namespace vcam_identity {

static const wchar_t *const identity_key = VCAM_IDENTITY_KEY_W;
static const wchar_t *const applied_key = VCAM_IDENTITY_KEY_W L"\\Applied";

/* ------------------------------------------------------------------------ */
/* registry                                                                  */
/* ------------------------------------------------------------------------ */

static bool ReadValue(const wchar_t *subkey, const wchar_t *value, std::wstring &out)
{
	HKEY key = nullptr;
	wchar_t buffer[256];
	DWORD size = sizeof(buffer);
	LSTATUS status;

	if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, subkey, 0, KEY_READ | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS) {
		return false;
	}

	status = RegQueryValueExW(key, value, nullptr, nullptr, (LPBYTE)buffer, &size);
	RegCloseKey(key);

	if (status != ERROR_SUCCESS || size < sizeof(wchar_t)) {
		return false;
	}

	/* The stored size includes the terminator; drop it and defensively
	 * terminate anything that arrived unterminated. */
	size_t chars = size / sizeof(wchar_t);
	const size_t capacity = sizeof(buffer) / sizeof(buffer[0]);
	if (chars > capacity) {
		chars = capacity;
	}
	if (chars > 0 && buffer[chars - 1] == L'\0') {
		--chars;
	}
	buffer[chars] = L'\0';

	out.assign(buffer, chars);
	return !out.empty();
}

static StoredIdentity ReadStored(const wchar_t *subkey)
{
	StoredIdentity stored;

	stored.has_name = ReadValue(subkey, L"Name", stored.values.name);
	stored.has_vidpid = ReadValue(subkey, L"Vid", stored.values.vid) && ReadValue(subkey, L"Pid", stored.values.pid);
	stored.has_serial = ReadValue(subkey, L"Serial", stored.values.serial);

	if (!stored.has_vidpid) {
		stored.values.vid.clear();
		stored.values.pid.clear();
	}

	return stored;
}

StoredIdentity read_identity()
{
	StoredIdentity applied = ReadStored(applied_key);

	/* The module writes all four values on every registration, so any value
	 * here means the Applied key is authoritative. */
	if (applied.has_name || applied.has_vidpid || applied.has_serial) {
		applied.applied = true;
		return applied;
	}

	StoredIdentity stored = ReadStored(identity_key);

	/* Nothing stored yet (fresh install, or a module that predates the
	 * Applied key): the compiled identity is what the next registration
	 * applies, so show that instead of empty fields. */
	if (!stored.has_name) {
		stored.values.name = VCAM_IDENTITY_DEFAULT_NAME_W;
		stored.has_name = true;
	}

	if (!stored.has_vidpid) {
		const wchar_t *vid = wcsstr(VCAM_IDENTITY_DEFAULT_VIDPID_W, L"vid_");
		const wchar_t *pid = wcsstr(VCAM_IDENTITY_DEFAULT_VIDPID_W, L"&pid_");

		if (vid != nullptr && pid != nullptr) {
			stored.values.vid.assign(vid + 4, 4);
			stored.values.pid.assign(pid + 5, 4);
			stored.has_vidpid = true;
		}
	}

	return stored;
}

/* ------------------------------------------------------------------------ */
/* validation                                                                */
/* ------------------------------------------------------------------------ */

static bool IsAsciiHex(wchar_t c)
{
	return (c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f') || (c >= L'A' && c <= L'F');
}

static bool IsAsciiSerialChar(wchar_t c)
{
	if ((c >= L'0' && c <= L'9') || (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z')) {
		return true;
	}

	return c == L'-' || c == L'_' || c == L'.' || c == L'&' || c == L' ';
}

static bool IsHex4(const std::wstring &text)
{
	if (text.size() != 4) {
		return false;
	}

	for (wchar_t c : text) {
		if (!IsAsciiHex(c)) {
			return false;
		}
	}

	return true;
}

ValidationError validate(const Identity &identity)
{
	/* 127 characters is the friendly-name limit the module enforces. */
	if (identity.name.empty() || identity.name.size() > 127) {
		return ValidationError::Name;
	}

	if (identity.vid.empty() != identity.pid.empty()) {
		return ValidationError::VidPid;
	}

	if (!identity.vid.empty() && (!IsHex4(identity.vid) || !IsHex4(identity.pid))) {
		return ValidationError::VidPid;
	}

	if (!identity.serial.empty()) {
		if (identity.serial.size() > 32) {
			return ValidationError::Serial;
		}

		for (wchar_t c : identity.serial) {
			if (!IsAsciiSerialChar(c)) {
				return ValidationError::Serial;
			}
		}

		/* A serial outside the camera model's format would be regenerated
		 * at registration, silently discarding what the user typed. */
		if (!identity.vid.empty() && !vcam_serial_matches_format(identity.serial.c_str(), identity.vid.c_str(),
									 identity.pid.c_str())) {
			return ValidationError::SerialFormat;
		}
	}

	return ValidationError::None;
}

/* ------------------------------------------------------------------------ */
/* helper discovery                                                          */
/* ------------------------------------------------------------------------ */

std::wstring find_helper(const std::wstring &exe_dir)
{
	/* Installed, portable, and build-tree rundir layouts all keep obs64.exe
	 * in bin\64bit and the camera files in core\win-dshow\data. The other two
	 * entries cover layouts where the executable sits closer to the root. */
	static const wchar_t *const candidates[] = {
		L"..\\..\\core\\win-dshow\\data\\vcamctl.exe",
		L"..\\core\\win-dshow\\data\\vcamctl.exe",
		L"vcamctl.exe",
	};

	if (exe_dir.empty()) {
		return std::wstring();
	}

	for (const wchar_t *relative : candidates) {
		std::wstring joined = exe_dir + L"\\" + relative;
		wchar_t full[1024];
		const DWORD capacity = (DWORD)(sizeof(full) / sizeof(full[0]));
		DWORD length = GetFullPathNameW(joined.c_str(), capacity, full, nullptr);

		if (length == 0 || length >= capacity) {
			continue;
		}

		DWORD attributes = GetFileAttributesW(full);
		if (attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
			return std::wstring(full);
		}
	}

	return std::wstring();
}

/* ------------------------------------------------------------------------ */
/* edit diff                                                                 */
/* ------------------------------------------------------------------------ */

static bool EqualsNoCase(const std::wstring &left, const std::wstring &right)
{
	if (left.size() != right.size()) {
		return false;
	}

	for (size_t i = 0; i < left.size(); ++i) {
		if (towlower(left[i]) != towlower(right[i])) {
			return false;
		}
	}

	return true;
}

std::vector<std::wstring> diff_args(const Identity &before, const Identity &after)
{
	std::vector<std::wstring> args;

	if (before.name != after.name) {
		args.push_back(L"--name");
		args.push_back(after.name);
	}

	if (!EqualsNoCase(before.vid, after.vid) || !EqualsNoCase(before.pid, after.pid)) {
		args.push_back(L"--vid");
		args.push_back(after.vid);
		args.push_back(L"--pid");
		args.push_back(after.pid);
	}

	if (before.serial != after.serial) {
		args.push_back(L"--serial");
		args.push_back(after.serial);
	}

	return args;
}

/* ------------------------------------------------------------------------ */
/* elevated helper                                                           */
/* ------------------------------------------------------------------------ */

/* Quotes one argument for a Windows command line per CommandLineToArgvW
 * rules: backslash runs preceding a quote (or the closing delimiter) are
 * doubled so an embedded quote can never split the argument. */
static std::wstring QuoteArg(const std::wstring &arg)
{
	std::wstring out;
	int backslashes = 0;

	for (wchar_t c : arg) {
		if (c == L'\\') {
			++backslashes;
			continue;
		}
		if (c == L'"') {
			out.append((size_t)backslashes * 2 + 1, L'\\');
		} else if (backslashes > 0) {
			out.append((size_t)backslashes, L'\\');
		}
		backslashes = 0;
		out.push_back(c);
	}
	out.append((size_t)backslashes * 2, L'\\');

	return L"\"" + out + L"\"";
}

RunResult run_elevated(const std::wstring &helper, const std::vector<std::wstring> &args, unsigned long timeout_ms)
{
	RunResult result;

	if (helper.empty()) {
		result.error = ERROR_FILE_NOT_FOUND;
		return result;
	}

	std::wstring parameters;
	for (const std::wstring &arg : args) {
		if (!parameters.empty()) {
			parameters.push_back(L' ');
		}
		parameters += QuoteArg(arg);
	}

	SHELLEXECUTEINFOW info = {};
	info.cbSize = sizeof(info);
	info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
	info.lpVerb = L"runas";
	info.lpFile = helper.c_str();
	info.lpParameters = parameters.c_str();
	info.nShow = SW_HIDE;

	if (!ShellExecuteExW(&info)) {
		result.error = GetLastError();
		result.status = result.error == ERROR_CANCELLED ? RunResult::Status::Cancelled : RunResult::Status::Failed;
		return result;
	}

	if (info.hProcess == nullptr) {
		result.error = ERROR_INVALID_HANDLE;
		return result;
	}

	DWORD wait = WaitForSingleObject(info.hProcess, (DWORD)timeout_ms);
	DWORD exit_code = 0;

	if (wait == WAIT_OBJECT_0 && GetExitCodeProcess(info.hProcess, &exit_code)) {
		result.status = RunResult::Status::Completed;
		result.exit_code = exit_code;
	} else if (wait == WAIT_TIMEOUT) {
		result.status = RunResult::Status::TimedOut;
		result.error = ERROR_TIMEOUT;
	} else {
		result.error = GetLastError();
	}

	CloseHandle(info.hProcess);
	return result;
}

} // namespace vcam_identity
