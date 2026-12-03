# Device identity defaults for the virtual camera. Included by both consumers
# of the brand strings - the camera module (binary metadata, registry friendly
# name) and the settings dialog (which registry key holds the runtime identity)
# - so the two can never drift. CMakePresets.json supplies the values as cache
# entries; a build without presets falls back to the C920 identity here.

if(NOT VIRTUALCAM_BRAND_NAME)
  set(VIRTUALCAM_BRAND_NAME "Logitech HD Pro Webcam C920")
endif()
if(NOT VIRTUALCAM_BRAND_COMPANY)
  set(VIRTUALCAM_BRAND_COMPANY "Logitech")
endif()
if(NOT VIRTUALCAM_LEGAL_COPYRIGHT)
  set(VIRTUALCAM_LEGAL_COPYRIGHT "(C) Logitech. All rights reserved.")
endif()
if(NOT VIRTUALCAM_COMMENTS)
  set(VIRTUALCAM_COMMENTS "HD Pro Webcam C920 driver component")
endif()
if(NOT VIRTUALCAM_DEVICE_VIDPID)
  set(VIRTUALCAM_DEVICE_VIDPID "vid_046d&pid_082d")
endif()
