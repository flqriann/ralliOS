################################################################################
#
# piper-bin  (Sprachausgabe für Navi-Ansagen, fertiges aarch64-Programm)
#
################################################################################

PIPER_BIN_VERSION = 2023.11.14-2
PIPER_BIN_SOURCE = piper_linux_aarch64.tar.gz
PIPER_BIN_SITE = https://github.com/rhasspy/piper/releases/download/$(PIPER_BIN_VERSION)
PIPER_BIN_LICENSE = MIT (piper), GPL-3.0+ (espeak-ng), MIT (onnxruntime)
PIPER_BIN_STRIP_COMPONENTS = 1

# Stimme "Kerstin" (de_DE, low)
PIPER_BIN_VOICE_URL = https://huggingface.co/rhasspy/piper-voices/resolve/v1.0.0/de/de_DE/kerstin/low
PIPER_BIN_EXTRA_DOWNLOADS = \
	$(PIPER_BIN_VOICE_URL)/de_DE-kerstin-low.onnx \
	$(PIPER_BIN_VOICE_URL)/de_DE-kerstin-low.onnx.json

define PIPER_BIN_INSTALL_TARGET_CMDS
	$(INSTALL) -d -m 0755 $(TARGET_DIR)/usr/lib/piper $(TARGET_DIR)/usr/share/piper
	cp -a $(@D)/piper $(@D)/lib*.so* $(@D)/espeak-ng-data $(TARGET_DIR)/usr/lib/piper/
	chmod -R go-w,a+rX $(TARGET_DIR)/usr/lib/piper
	chmod 0755 $(TARGET_DIR)/usr/lib/piper/piper
	$(INSTALL) -m 0644 $(PIPER_BIN_DL_DIR)/de_DE-kerstin-low.onnx \
		$(PIPER_BIN_DL_DIR)/de_DE-kerstin-low.onnx.json $(TARGET_DIR)/usr/share/piper/
	ln -sf ../lib/piper/piper $(TARGET_DIR)/usr/bin/piper
endef

$(eval $(generic-package))
