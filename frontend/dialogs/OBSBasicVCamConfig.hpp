#pragma once

#include "ui_OBSBasicVCamConfig.h"

#include <utility/VCamConfig.hpp>

#include <QDialog>

#ifdef _WIN32
#include "vcam-identity.hpp"
#endif

class OBSBasicVCamConfig : public QDialog {
	Q_OBJECT

	VCamConfig config;

	bool vcamActive;
	VCamOutputType activeType;
	bool requireRestart;

#ifdef _WIN32
	/* Identity as displayed when the dialog opened: Apply sends only the
	 * fields that differ from it, so an untouched Apply cannot freeze the
	 * current identity into registry overrides. */
	vcam_identity::Identity loadedIdentity;
#endif

public:
	explicit OBSBasicVCamConfig(const VCamConfig &config, bool VCamActive, QWidget *parent = 0);

private slots:
	void OutputTypeChanged();
	void UpdateConfig();
#if defined(_WIN32) || defined(__linux__)
	void IdentityPresetChanged();
	void IdentityApply();
#endif
#ifdef _WIN32
	void IdentityGenerate();
	void IdentityReset();
#endif

private:
#ifdef _WIN32
	void ReloadIdentity();
#endif

	std::unique_ptr<Ui::OBSBasicVCamConfig> ui;

signals:
	void Accepted(const VCamConfig &config);
	void AcceptedAndRestart(const VCamConfig &config);
};
