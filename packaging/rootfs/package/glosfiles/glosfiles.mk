################################################################################
#
# glosfiles - Explorador de Arquivos do goodluckOS
#
################################################################################

GLOSFILES_VERSION = 1.0.2
GLOSFILES_SITE = $(GLOSFILES_PKGDIR)
GLOSFILES_SITE_METHOD = local

define GLOSFILES_BUILD_CMDS
	$(TARGET_CXX) $(TARGET_CXXFLAGS) -std=c++17 -O2 -Wall -Wextra \
		-o $(@D)/glosfiles \
		$(@D)/main.cpp $(@D)/app.cpp $(@D)/canvas.cpp $(@D)/pathutil.cpp \
		$(@D)/fsops.cpp $(@D)/policy.cpp $(@D)/keyboard.cpp $(@D)/input.cpp
endef

define GLOSFILES_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/glosfiles $(TARGET_DIR)/usr/bin/glosfiles
endef

$(eval $(generic-package))
