#pragma once

/* Windows virtual camera identity plumbing shared by the Virtual Camera
 * configuration dialog: locating the elevated helper, reading the identity the
 * last registration actually applied, validating and diffing user edits, and
 * running the helper elevated while reporting its real result.
 *
 * Deliberately Qt-free: the dialog is a thin shell around this unit, which
 * keeps the decision logic testable without an OBS frontend build. */

#include <string>
#include <vector>

namespace vcam_identity {

/* The four identity values. An empty vid/pid means "no override"; an empty
 * serial means "no stored serial". */
struct Identity {
	std::wstring name;
	std::wstring vid;
	std::wstring pid;
	std::wstring serial;
};

/* Identity values plus which of them are available. */
struct StoredIdentity {
	Identity values;
	bool has_name = false;
	bool has_vidpid = false;
	bool has_serial = false;

	/* True when the module recorded the identity it registered (the Applied
	 * key). False means these are the pending overrides backed by the
	 * compiled build default, e.g. on a fresh install or an installed module
	 * that predates that key. */
	bool applied = false;
};

enum class ValidationError {
	None,
	Name,
	VidPid,
	Serial,
	SerialFormat,
};

/* Admin-free validation of a desired identity; mirrors the rules vcamctl
 * enforces so the dialog rejects bad input before prompting for UAC. */
ValidationError validate(const Identity &identity);

/* Absolute path of vcamctl.exe for the layout exe_dir belongs to (installed,
 * portable, or build-tree rundir), or an empty string when it is missing. */
std::wstring find_helper(const std::wstring &exe_dir);

/* Identity the last registration applied, falling back to the stored
 * overrides when the installed module predates the Applied key. */
StoredIdentity read_identity();

/* Helper arguments carrying the edit "after" over the state "before";
 * empty when nothing changed. An empty vid/pid or serial clears that
 * override instead of keeping the stored value. */
std::vector<std::wstring> diff_args(const Identity &before, const Identity &after);

struct RunResult {
	enum class Status {
		Completed, /* the process ran; exit_code is valid */
		Cancelled, /* the user dismissed the elevation prompt */
		TimedOut,
		Failed, /* could not start at all; error is valid */
	};

	Status status = Status::Failed;
	unsigned long exit_code = 0;
	unsigned long error = 0;
};

/* Runs the helper elevated and waits for it to finish, so the caller can
 * report the real outcome instead of "requested". */
RunResult run_elevated(const std::wstring &helper, const std::vector<std::wstring> &args,
		       unsigned long timeout_ms = 120000);

} // namespace vcam_identity
