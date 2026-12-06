################################################################################
#
# ralliart-hu
#
################################################################################

RALLIART_HU_VERSION = 0.1.0
RALLIART_HU_SITE = $(BR2_EXTERNAL_RALLIART_PATH)/../app
RALLIART_HU_SITE_METHOD = local
RALLIART_HU_LICENSE = GPL-3.0+
RALLIART_HU_DEPENDENCIES = \
	host-pkgconf host-qt6base host-qt6declarative \
	qt6base qt6declarative qt6svg \
	alsa-lib gstreamer1 gst1-plugins-base

RALLIART_HU_CONF_OPTS = \
	-DQT_HOST_PATH=$(HOST_DIR) \
	-DRHU_WITH_GSTREAMER=ON \
	-DRHU_WITH_ALSA=ON \
	-DRHU_WITH_BLUEZ=ON \
	-DRHU_WITH_MAPLIBRE=ON \
	-DRHU_WITH_VALHALLA=ON

# Navigation: Karte (MapLibre), Routing (Valhalla), Suche (Qt SQL), Ansagen (Piper)
RALLIART_HU_DEPENDENCIES += maplibre-native-qt valhalla boost piper-bin

ifeq ($(BR2_PACKAGE_RALLIART_HU_ANDROIDAUTO),y)
RALLIART_HU_DEPENDENCIES += aasdk protobuf
RALLIART_HU_CONF_OPTS += -DRHU_WITH_ANDROIDAUTO=ON
else
RALLIART_HU_CONF_OPTS += -DRHU_WITH_ANDROIDAUTO=OFF
endif

$(eval $(cmake-package))
