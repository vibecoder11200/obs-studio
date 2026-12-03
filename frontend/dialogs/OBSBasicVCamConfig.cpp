#include "OBSBasicVCamConfig.hpp"

#include <OBSApp.hpp>

#include <QRandomGenerator>
#include <QRegularExpression>

#include "virtualcam-serial.h"

#include "moc_OBSBasicVCamConfig.cpp"

#ifdef _WIN32
#include "vcam-identity.hpp"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QMessageBox>
#endif

#ifdef __linux__
#include <QMessageBox>

#include <util/config-file.h>
#endif

/* The 12 verified camera presets, in the locked order, as plain string
 * literals (check-preset-coherence.ps1 regex-parses these rows); "Custom"
 * is appended after the table. Mirrors the pair table in
 * virtualcam-serial.h and the serial_formats rows in
 * tools/vcam-audit/blocklist.json (CI cross-checks the three). */
#if defined(_WIN32) || defined(__linux__)
struct VCamPreset {
	const char *name;
	const char *vid;
	const char *pid;
	vcam_serial_format serial_kind;
};

static const VCamPreset presets[] = {
	{"Logitech HD Pro Webcam C920", "046D", "082D", VCAM_SERIAL_8HEX},
	{"Logitech C922 Pro Stream Webcam", "046D", "085C", VCAM_SERIAL_8HEX},
	{"Logitech Webcam C930e", "046D", "0843", VCAM_SERIAL_8HEX},
	{"Logitech BRIO Ultra HD Webcam", "046D", "085E", VCAM_SERIAL_8DIGIT},
	{"Logitech Brio 500", "046D", "0943", VCAM_SERIAL_12ALNUM},
	{"Elgato Facecam", "0FD9", "0078", VCAM_SERIAL_ELGATO},
	{"ACER HD User Facing", "04F2", "B76F", VCAM_SERIAL_LOCATION},
	{"HP TrueVision HD Camera", "0408", "5365", VCAM_SERIAL_LOCATION},
	{"Lenovo EasyCamera", "5986", "0652", VCAM_SERIAL_LOCATION},
	{"Integrated_Webcam_HD", "0C45", "6723", VCAM_SERIAL_LOCATION},
	{"USB2.0 HD UVC WebCam", "13D3", "56A2", VCAM_SERIAL_LOCATION},
	{"HD Camera", "0408", "1110", VCAM_SERIAL_LOCATION},
};

static const int preset_count = (int)(sizeof(presets) / sizeof(presets[0]));
#endif /* _WIN32 || __linux__ */

#ifdef _WIN32
/* Random serial in the format of the given vid/pid (QRandomGenerator is
 * CSPRNG-backed). */
static QString GenerateSerialFor(const wchar_t *vid, const wchar_t *pid)
{
	uint8_t entropy[16];
	wchar_t out[33];
	auto *rng = QRandomGenerator::system();

	for (int i = 0; i < 4; ++i) {
		quint32 v = rng->generate();
		entropy[4 * i + 0] = (uint8_t)(v >> 24);
		entropy[4 * i + 1] = (uint8_t)(v >> 16);
		entropy[4 * i + 2] = (uint8_t)(v >> 8);
		entropy[4 * i + 3] = (uint8_t)v;
	}

	vcam_format_serial(vcam_serial_format_for(vid, pid), entropy, out, _countof(out));
	return QString::fromWCharArray(out);
}
#endif

OBSBasicVCamConfig::OBSBasicVCamConfig(const VCamConfig &_config, bool _vcamActive, QWidget *parent)
	: config(_config),
	  vcamActive(_vcamActive),
	  activeType(_config.type),
	  QDialog(parent),
	  ui(new Ui::OBSBasicVCamConfig)
{
	setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

	ui->setupUi(this);

	ui->outputType->addItem(QTStr("Basic.VCam.OutputType.Program"), (int)VCamOutputType::ProgramView);
	ui->outputType->addItem(QTStr("StudioMode.Preview"), (int)VCamOutputType::PreviewOutput);
	ui->outputType->addItem(QTStr("Basic.Scene"), (int)VCamOutputType::SceneOutput);
	ui->outputType->addItem(QTStr("Basic.Main.Source"), (int)VCamOutputType::SourceOutput);

	ui->outputType->setCurrentIndex(ui->outputType->findData((int)config.type));
	OutputTypeChanged();
	connect(ui->outputType, &QComboBox::currentIndexChanged, this, &OBSBasicVCamConfig::OutputTypeChanged);

	connect(ui->buttonBox, &QDialogButtonBox::accepted, this, &OBSBasicVCamConfig::UpdateConfig);

#if defined(_WIN32) || defined(__linux__)
	/* The 12 verified presets + Custom. Dialog open only displays the
	 * stored identity; fresh serials are generated ONLY on an explicit
	 * preset selection or Generate click, so an open-and-Apply cannot
	 * rotate the identity (red-team finding 9). */
	for (const VCamPreset &preset : presets) {
		ui->identityPreset->addItem(preset.name);
	}
	ui->identityPreset->addItem(QTStr("Basic.VCam.Identity.Preset.Custom"));

#ifdef __linux__
	/* Runtime identity on Linux is the card label the plugin applies at
	 * modprobe (consumed by StartVirtualCam): preset + name + Apply are
	 * enough; VID/PID/serial/reset are Windows-only (vcamctl + UAC) and
	 * the hint text describes that flow. Apply stays visible — it is the
	 * commit path. */
	ui->identityName->setMaxLength(31); /* kernel card_label[32] */
	ui->identityVidLabel->setVisible(false);
	ui->identityVid->setVisible(false);
	ui->identityPidLabel->setVisible(false);
	ui->identityPid->setVisible(false);
	ui->identitySerialLabel->setVisible(false);
	ui->identitySerial->setVisible(false);
	ui->identityGenerate->setVisible(false);
	ui->identityReset->setVisible(false);
	ui->identityHint->setVisible(false);

	/* The stored label is the config value written by this dialog. */
	const char *storedLabel = config_get_string(App()->GetUserConfig(), "VirtualCamera", "CardLabel");
	QString storedName;
	if (storedLabel && *storedLabel) {
		storedName = QString::fromUtf8(storedLabel).left(31);
		ui->identityName->setText(storedName);
	}

	int match = -1;
	if (!storedName.isEmpty()) {
		for (int i = 0; i < preset_count; ++i) {
			if (storedName.compare(QLatin1String(presets[i].name)) == 0) {
				match = i;
				break;
			}
		}
	}

	/* Select the matching preset without firing the generate path. */
	ui->identityPreset->blockSignals(true);
	ui->identityPreset->setCurrentIndex(match >= 0 ? match : preset_count);
	ui->identityPreset->blockSignals(false);
#endif

	connect(ui->identityPreset, &QComboBox::currentIndexChanged, this,
		&OBSBasicVCamConfig::IdentityPresetChanged);
	connect(ui->identityApply, &QPushButton::clicked, this, &OBSBasicVCamConfig::IdentityApply);
#ifdef _WIN32
	connect(ui->identityGenerate, &QPushButton::clicked, this, &OBSBasicVCamConfig::IdentityGenerate);
	connect(ui->identityReset, &QPushButton::clicked, this, &OBSBasicVCamConfig::IdentityReset);

	/* Show the identity the last registration applied. Without this the
	 * fields stay blank on a stock install (the compiled identity carries no
	 * registry override), which reads as "the dialog lost my identity". */
	ReloadIdentity();
#endif
#endif /* _WIN32 || __linux__ */

#if !defined(_WIN32) && !defined(__linux__)
	/* Runtime identity is a Windows/Linux feature; the macOS identity is
	 * compile-time (name changes need camera-extension re-signing). */
	ui->identityGroup->setVisible(false);
#endif
}

void OBSBasicVCamConfig::OutputTypeChanged()
{
	VCamOutputType type = (VCamOutputType)ui->outputType->currentData().toInt();
	ui->outputSelection->setDisabled(false);

	auto list = ui->outputSelection;
	list->clear();

	switch (type) {
	case VCamOutputType::Invalid:
	case VCamOutputType::ProgramView:
	case VCamOutputType::PreviewOutput:
		ui->outputSelection->setDisabled(true);
		list->addItem(QTStr("Basic.VCam.OutputSelection.NoSelection"));
		break;
	case VCamOutputType::SceneOutput: {
		// Scenes in default order
		BPtr<char *> scenes = obs_frontend_get_scene_names();
		for (char **temp = scenes; *temp; temp++) {
			list->addItem(*temp);

			if (config.scene.compare(*temp) == 0) {
				list->setCurrentIndex(list->count() - 1);
			}
		}
		break;
	}
	case VCamOutputType::SourceOutput: {
		// Sources in alphabetical order
		std::vector<std::string> sources;
		auto AddSource = [&](obs_source_t *source) {
			auto name = obs_source_get_name(source);

			if (!(obs_source_get_output_flags(source) & OBS_SOURCE_VIDEO)) {
				return;
			}

			sources.push_back(name);
		};
		using AddSource_t = decltype(AddSource);

		obs_enum_sources(
			[](void *data, obs_source_t *source) {
				auto &AddSource = *static_cast<AddSource_t *>(data);
				if (!obs_source_removed(source)) {
					AddSource(source);
				}
				return true;
			},
			static_cast<void *>(&AddSource));

		// Sort and select current item
		sort(sources.begin(), sources.end());
		for (auto &&source : sources) {
			list->addItem(source.c_str());

			if (config.source == source) {
				list->setCurrentIndex(list->count() - 1);
			}
		}
		break;
	}
	}

	if (!vcamActive) {
		return;
	}

	requireRestart = (activeType == VCamOutputType::ProgramView && type != VCamOutputType::ProgramView) ||
			 (activeType != VCamOutputType::ProgramView && type == VCamOutputType::ProgramView);

	ui->warningLabel->setVisible(requireRestart);
}

void OBSBasicVCamConfig::UpdateConfig()
{
	VCamOutputType type = (VCamOutputType)ui->outputType->currentData().toInt();
	switch (type) {
	case VCamOutputType::ProgramView:
	case VCamOutputType::PreviewOutput:
		break;
	case VCamOutputType::SceneOutput:
		config.scene = ui->outputSelection->currentText().toStdString();
		break;
	case VCamOutputType::SourceOutput:
		config.source = ui->outputSelection->currentText().toStdString();
		break;
	default:
		// unknown value, don't save type
		return;
	}

	config.type = type;

	if (requireRestart) {
		emit AcceptedAndRestart(config);
	} else {
		emit Accepted(config);
	}
}

#if defined(_WIN32) || defined(__linux__)
void OBSBasicVCamConfig::IdentityPresetChanged()
{
	/* "Custom" (last entry) keeps whatever is in the fields. */
	int index = ui->identityPreset->currentIndex();
	if (index < 0 || index >= preset_count) {
		return;
	}

	ui->identityName->setText(presets[index].name);

#ifdef _WIN32
	ui->identityVid->setText(presets[index].vid);
	ui->identityPid->setText(presets[index].pid);
	ui->identitySerial->setText(GenerateSerialFor(QString::fromLatin1(presets[index].vid).toStdWString().c_str(),
						      QString::fromLatin1(presets[index].pid).toStdWString().c_str()));
#endif
}

#ifdef _WIN32
/* Fills the fields from the identity the last registration applied (or the
 * pending overrides), then records that state so Apply can send only the
 * fields the user actually edited. */
void OBSBasicVCamConfig::ReloadIdentity()
{
	const vcam_identity::StoredIdentity stored = vcam_identity::read_identity();

	ui->identityName->setText(QString::fromStdWString(stored.values.name));
	ui->identityVid->setText(QString::fromStdWString(stored.values.vid).toUpper());
	ui->identityPid->setText(QString::fromStdWString(stored.values.pid).toUpper());
	ui->identitySerial->setText(QString::fromStdWString(stored.values.serial));

	loadedIdentity.name = ui->identityName->text().toStdWString();
	loadedIdentity.vid = ui->identityVid->text().toStdWString();
	loadedIdentity.pid = ui->identityPid->text().toStdWString();
	loadedIdentity.serial = ui->identitySerial->text().toStdWString();

	int match = -1;
	if (loadedIdentity.vid.size() == 4 && loadedIdentity.pid.size() == 4) {
		const QString vid = ui->identityVid->text();
		const QString pid = ui->identityPid->text();

		for (int i = 0; i < preset_count; ++i) {
			if (vid.compare(QLatin1String(presets[i].vid), Qt::CaseInsensitive) == 0 &&
			    pid.compare(QLatin1String(presets[i].pid), Qt::CaseInsensitive) == 0) {
				match = i;
				break;
			}
		}
	}

	ui->identityPreset->blockSignals(true);
	ui->identityPreset->setCurrentIndex(match >= 0 ? match : preset_count);
	ui->identityPreset->blockSignals(false);
}
#endif

void OBSBasicVCamConfig::IdentityApply()
{
	QString name = ui->identityName->text().trimmed();
	QString vid = ui->identityVid->text().trimmed();
	QString pid = ui->identityPid->text().trimmed();
	QString serial = ui->identitySerial->text().trimmed();

#ifdef __linux__
	/* The Linux commit path: persist the card label to the user config so
	   the plugin applies it at the next virtual camera start. */
	if (name.isEmpty()) {
		QMessageBox::warning(this, QTStr("Basic.VCam.Identity.Title"), QTStr("Basic.VCam.Identity.InvalidName"));
		return;
	}

	config_set_string(App()->GetUserConfig(), "VirtualCamera", "CardLabel", name.toUtf8().constData());
	config_save_safe(App()->GetUserConfig(), "tmp", nullptr);

	QMessageBox::information(this, QTStr("Basic.VCam.Identity.Title"),
				 QTStr("Basic.VCam.Identity.ApplyLinuxNote"));
	UNUSED_PARAMETER(vid);
	UNUSED_PARAMETER(pid);
	UNUSED_PARAMETER(serial);
#else
	vcam_identity::Identity wanted;
	wanted.name = name.toStdWString();
	wanted.vid = vid.toStdWString();
	wanted.pid = pid.toStdWString();
	wanted.serial = serial.toStdWString();

	switch (vcam_identity::validate(wanted)) {
	case vcam_identity::ValidationError::None:
		break;
	case vcam_identity::ValidationError::Name:
		QMessageBox::warning(this, QTStr("Basic.VCam.Identity.Title"),
				     QTStr("Basic.VCam.Identity.InvalidName"));
		return;
	case vcam_identity::ValidationError::VidPid:
		QMessageBox::warning(this, QTStr("Basic.VCam.Identity.Title"),
				     QTStr("Basic.VCam.Identity.InvalidVidPid"));
		return;
	case vcam_identity::ValidationError::Serial:
		QMessageBox::warning(this, QTStr("Basic.VCam.Identity.Title"),
				     QTStr("Basic.VCam.Identity.InvalidSerial"));
		return;
	case vcam_identity::ValidationError::SerialFormat:
		QMessageBox::warning(this, QTStr("Basic.VCam.Identity.Title"),
				     QTStr("Basic.VCam.Identity.InvalidSerialFormat"));
		return;
	}

	/* Only edited fields are sent: an untouched Apply must not freeze the
	 * current identity into registry overrides, and a cleared field asks
	 * for that override to be removed. */
	const std::vector<std::wstring> args = vcam_identity::diff_args(loadedIdentity, wanted);
	if (args.empty()) {
		QMessageBox::information(this, QTStr("Basic.VCam.Identity.Title"),
					 QTStr("Basic.VCam.Identity.NoChanges"));
		return;
	}

	const std::wstring helper = vcam_identity::find_helper(QCoreApplication::applicationDirPath().toStdWString());
	if (helper.empty()) {
		QMessageBox::warning(this, QTStr("Basic.VCam.Identity.Title"), QTStr("Basic.VCam.Identity.NoHelper"));
		return;
	}

	QGuiApplication::setOverrideCursor(Qt::WaitCursor);
	const vcam_identity::RunResult result = vcam_identity::run_elevated(helper, args);
	QGuiApplication::restoreOverrideCursor();

	switch (result.status) {
	case vcam_identity::RunResult::Status::Cancelled:
		QMessageBox::information(this, QTStr("Basic.VCam.Identity.Title"),
					 QTStr("Basic.VCam.Identity.ApplyCancelled"));
		return;
	case vcam_identity::RunResult::Status::TimedOut:
		QMessageBox::warning(this, QTStr("Basic.VCam.Identity.Title"),
				     QTStr("Basic.VCam.Identity.ApplyTimeout"));
		return;
	case vcam_identity::RunResult::Status::Failed:
		QMessageBox::warning(this, QTStr("Basic.VCam.Identity.Title"),
				     QTStr("Basic.VCam.Identity.ApplyStartFailed").arg((qulonglong)result.error));
		return;
	case vcam_identity::RunResult::Status::Completed:
		break;
	}

	if (result.exit_code != 0) {
		QMessageBox::warning(this, QTStr("Basic.VCam.Identity.Title"),
				     QTStr("Basic.VCam.Identity.ApplyExitCode").arg((qulonglong)result.exit_code));
		return;
	}

	ReloadIdentity();
	QMessageBox::information(this, QTStr("Basic.VCam.Identity.Title"), QTStr("Basic.VCam.Identity.ApplySucceeded"));
#endif /* __linux__ */
}

#ifdef _WIN32
void OBSBasicVCamConfig::IdentityGenerate()
{
	QString vid = ui->identityVid->text().trimmed();
	QString pid = ui->identityPid->text().trimmed();

	/* The format follows the pair, so the pair has to be valid first; an
	 * unvalidated fallback would generate a serial the module then
	 * regenerates at registration. */
	QRegularExpression hex(QStringLiteral("^[0-9A-Fa-f]{4}$"));
	if (!hex.match(vid).hasMatch() || !hex.match(pid).hasMatch()) {
		QMessageBox::warning(this, QTStr("Basic.VCam.Identity.Title"), QTStr("Basic.VCam.Identity.InvalidVidPid"));
		return;
	}

	ui->identitySerial->setText(GenerateSerialFor(vid.toStdWString().c_str(), pid.toStdWString().c_str()));
}

void OBSBasicVCamConfig::IdentityReset()
{
	const std::wstring helper = vcam_identity::find_helper(QCoreApplication::applicationDirPath().toStdWString());
	if (helper.empty()) {
		QMessageBox::warning(this, QTStr("Basic.VCam.Identity.Title"), QTStr("Basic.VCam.Identity.NoHelper"));
		return;
	}

	QGuiApplication::setOverrideCursor(Qt::WaitCursor);
	const vcam_identity::RunResult result = vcam_identity::run_elevated(helper, {L"reset"});
	QGuiApplication::restoreOverrideCursor();

	switch (result.status) {
	case vcam_identity::RunResult::Status::Cancelled:
		QMessageBox::information(this, QTStr("Basic.VCam.Identity.Title"),
					 QTStr("Basic.VCam.Identity.ApplyCancelled"));
		return;
	case vcam_identity::RunResult::Status::TimedOut:
		QMessageBox::warning(this, QTStr("Basic.VCam.Identity.Title"),
				     QTStr("Basic.VCam.Identity.ApplyTimeout"));
		return;
	case vcam_identity::RunResult::Status::Failed:
		QMessageBox::warning(this, QTStr("Basic.VCam.Identity.Title"),
				     QTStr("Basic.VCam.Identity.ApplyStartFailed").arg((qulonglong)result.error));
		return;
	case vcam_identity::RunResult::Status::Completed:
		break;
	}

	if (result.exit_code != 0) {
		QMessageBox::warning(this, QTStr("Basic.VCam.Identity.Title"),
				     QTStr("Basic.VCam.Identity.ApplyExitCode").arg((qulonglong)result.exit_code));
		return;
	}

	ReloadIdentity();
	QMessageBox::information(this, QTStr("Basic.VCam.Identity.Title"), QTStr("Basic.VCam.Identity.ResetSucceeded"));
}
#endif /* _WIN32 */

#endif /* _WIN32 || __linux__ */
