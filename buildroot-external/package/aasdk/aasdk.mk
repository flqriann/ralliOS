################################################################################
#
# aasdk
#
################################################################################

# Branch "newdev" (aap_protobuf-API). Commit bewusst gepinnt – die API aendert
# sich zwischen Commits. Beim Aktualisieren auch aasdk.hash anpassen.
AASDK_VERSION = 9bf6adf933665dee26532201719fac14a047ccf1
AASDK_SITE = $(call github,opencardev,aasdk,$(AASDK_VERSION))
AASDK_LICENSE = GPL-3.0+
AASDK_INSTALL_STAGING = YES
AASDK_DEPENDENCIES = boost libusb openssl protobuf host-protobuf

# Kein .git im Tarball -> Versionsinfo per Umgebung setzen
AASDK_CONF_ENV = \
	GIT_COMMIT_ID=$(AASDK_VERSION) \
	GIT_BRANCH=newdev \
	GIT_DESCRIBE=$(AASDK_VERSION)

# TARGET_ARCH absichtlich NICHT setzen: das CMake von aasdk wuerde sonst den
# Buildroot-Compiler durch /usr/bin/aarch64-linux-gnu-gcc ersetzen.
AASDK_CONF_OPTS = \
	-DSKIP_BUILD_PROTOBUF=ON \
	-DSKIP_BUILD_ABSL=ON \
	-DAASDK_TEST=OFF \
	-DAASDK_BENCHMARK=OFF \
	-DPROTOBUF_PROTOC_EXECUTABLE=$(HOST_DIR)/bin/protoc \
	-DProtobuf_PROTOC_EXECUTABLE=$(HOST_DIR)/bin/protoc

# Der beim Konfigurieren erzeugte include/aasdk/Version.hpp verdeckt die
# Quelldatei mit AASDK_MAJOR/AASDK_MINOR -> Konstanten in die Vorlage eintragen.
# (sed statt Patch: die Datei hat CRLF-Zeilenenden)
define AASDK_FIX_VERSION_HEADER
	$(SED) 's|^#include <string>|#include <cstdint>\n#include <string>\nstatic const uint16_t AASDK_MAJOR = 1;\nstatic const uint16_t AASDK_MINOR = 6;|' \
		$(@D)/include/aasdk/Version.hpp.in
	# ENGINE_cleanup() ist seit OpenSSL 1.1 wirkungslos; Buildroots OpenSSL hat keine Engines
	$(SED) 's|^\(\s*\)ENGINE_cleanup();|\1/* ENGINE_cleanup(); */|' \
		$(@D)/src/Transport/SSLWrapper.cpp
endef
AASDK_POST_PATCH_HOOKS += AASDK_FIX_VERSION_HEADER

$(eval $(cmake-package))
