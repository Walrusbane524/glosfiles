# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 Guilherme de Menezes Furtado
################################################################################
#
# glosfiles - file explorer for goodluckOS
#
################################################################################

GLOSFILES_VERSION = 1.3.0
GLOSFILES_SITE = $(GLOSFILES_PKGDIR)
GLOSFILES_SITE_METHOD = local
GLOSFILES_LICENSE = GPL-2.0-only
GLOSFILES_LICENSE_FILES = LICENSE

define GLOSFILES_BUILD_CMDS
	$(TARGET_CXX) $(TARGET_CXXFLAGS) -std=c++17 -O2 -Wall -Wextra \
		-o $(@D)/glosfiles \
		$(@D)/main.cpp $(@D)/app.cpp $(@D)/canvas.cpp $(@D)/pathutil.cpp \
		$(@D)/fsops.cpp $(@D)/policy.cpp $(@D)/keyboard.cpp $(@D)/input.cpp \
		$(@D)/textview.cpp
endef

define GLOSFILES_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/glosfiles $(TARGET_DIR)/usr/bin/glosfiles
	$(INSTALL) -D -m 0644 $(@D)/LICENSE $(TARGET_DIR)/usr/share/licenses/glosfiles/LICENSE
endef

$(eval $(generic-package))
