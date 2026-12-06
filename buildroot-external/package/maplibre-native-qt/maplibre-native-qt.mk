################################################################################
#
# maplibre-native-qt  (Vektorkarte, GPU-gerendert, offline über mbtiles://)
#
################################################################################

MAPLIBRE_NATIVE_QT_VERSION = 3.0.0
MAPLIBRE_NATIVE_QT_SOURCE = maplibre-native-qt_v$(MAPLIBRE_NATIVE_QT_VERSION)_Source.tar.bz2
MAPLIBRE_NATIVE_QT_SITE = https://github.com/maplibre/maplibre-native-qt/releases/download/v$(MAPLIBRE_NATIVE_QT_VERSION)
MAPLIBRE_NATIVE_QT_LICENSE = BSD-2-Clause
MAPLIBRE_NATIVE_QT_INSTALL_STAGING = YES
MAPLIBRE_NATIVE_QT_DEPENDENCIES = host-qt6base qt6base

# Nur die Kernbibliothek (QMapLibre::Core); ICU und SQLite intern,
# kein Qt Location / Widgets.
MAPLIBRE_NATIVE_QT_CONF_OPTS = \
	-DQT_HOST_PATH=$(HOST_DIR) \
	-DMLN_QT_WITH_LOCATION=OFF \
	-DMLN_QT_WITH_WIDGETS=OFF \
	-DMLN_QT_WITH_INTERNAL_ICU=ON \
	-DMLN_QT_WITH_INTERNAL_SQLITE=ON \
	-DMLN_QT_LIBRARY_ONLY=ON \
	-DBUILD_TESTING=OFF

# Tests brauchen Qt Test (nicht im Image) -> Testverzeichnis auslassen
define MAPLIBRE_NATIVE_QT_NO_TESTS
	$(SED) 's|^add_subdirectory(test)|# add_subdirectory(test)|' $(@D)/CMakeLists.txt
endef
MAPLIBRE_NATIVE_QT_POST_PATCH_HOOKS += MAPLIBRE_NATIVE_QT_NO_TESTS

$(eval $(cmake-package))
