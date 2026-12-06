################################################################################
#
# valhalla  (Offline-Routing als Bibliothek, ohne Server/Werkzeuge)
#
################################################################################

# Die Routing-Kacheln auf der SD-Karte müssen mit derselben Version gebaut
# werden (tools/build-mapdata.sh liest VALHALLA_VERSION aus dieser Datei).
VALHALLA_VERSION = 3.9.1
VALHALLA_SITE = https://github.com/valhalla/valhalla.git
VALHALLA_SITE_METHOD = git
VALHALLA_GIT_SUBMODULES = YES
VALHALLA_LICENSE = MIT
VALHALLA_INSTALL_STAGING = YES
VALHALLA_DEPENDENCIES = boost zlib lz4 protobuf host-protobuf host-pkgconf

VALHALLA_CONF_OPTS = \
	-DBUILD_SHARED_LIBS=ON \
	-DENABLE_TOOLS=OFF \
	-DENABLE_DATA_TOOLS=OFF \
	-DENABLE_SERVICES=OFF \
	-DENABLE_HTTP=OFF \
	-DENABLE_PYTHON_BINDINGS=OFF \
	-DENABLE_NODE_BINDINGS=OFF \
	-DENABLE_TESTS=OFF \
	-DENABLE_CCACHE=OFF \
	-DENABLE_GEOTIFF=OFF \
	-DENABLE_LZ4=ON \
	-DENABLE_SINGLE_FILES_WERROR=OFF \
	-DProtobuf_PROTOC_EXECUTABLE=$(HOST_DIR)/bin/protoc

# protobuf_generate_cpp ruft "protobuf::protoc" auf; im Cross-Build gibt es das
# Ziel nicht -> auf den Host-protoc zeigen lassen
define VALHALLA_HOST_PROTOC
	printf '%s\n' \
		'if(NOT TARGET protobuf::protoc)' \
		'  add_executable(protobuf::protoc IMPORTED)' \
		'  set_target_properties(protobuf::protoc PROPERTIES IMPORTED_LOCATION "$(HOST_DIR)/bin/protoc")' \
		'endif()' > $(@D)/proto/host-protoc.cmake
	$(SED) '1i include($${CMAKE_CURRENT_LIST_DIR}/host-protoc.cmake)' $(@D)/proto/CMakeLists.txt
endef
VALHALLA_POST_PATCH_HOOKS += VALHALLA_HOST_PROTOC

# Die installierten Header binden mitgelieferte Fremdbibliotheken ein
# (rapidjson, date, unordered_dense, vtzero/protozero) -> nur fürs Staging
define VALHALLA_INSTALL_VENDORED_HEADERS
	cp -r $(@D)/third_party/rapidjson/include/rapidjson \
		$(@D)/third_party/date/include/date \
		$(@D)/third_party/unordered_dense/include/ankerl \
		$(@D)/third_party/vtzero/include/vtzero \
		$(@D)/third_party/protozero/include/protozero \
		$(STAGING_DIR)/usr/include/
endef
VALHALLA_POST_INSTALL_STAGING_HOOKS += VALHALLA_INSTALL_VENDORED_HEADERS

$(eval $(cmake-package))
