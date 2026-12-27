# SPDX-License-Identifier: GPL-2.0-only
if(NOT CCXVIS_BUILD_GUI OR NOT CCXVIS_PARAVIEW_VTK_ROOT STREQUAL "/usr" OR
   NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR NOT CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64")
    message(FATAL_ERROR "EL9 packages require the x86_64 Linux GUI build with system ParaView OpenMPI")
endif()

set(CPACK_PACKAGE_NAME ccxvis)
set(CPACK_PACKAGE_VENDOR "CCXVis project")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Desktop viewer for CalculiX finite element results")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/junghoon-vane/CCXVis")
set(CPACK_PACKAGE_FILE_NAME "ccxvis-${PROJECT_VERSION}-el9-x86_64")
set(CPACK_GENERATOR "RPM;TGZ")
set(CPACK_STRIP_FILES ON)
set(CPACK_PACKAGE_RELOCATABLE OFF)
set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
set(CPACK_RPM_FILE_NAME RPM-DEFAULT)
set(CPACK_RPM_PACKAGE_RELEASE "1.el9")
set(CPACK_RPM_PACKAGE_LICENSE "GPL-2.0-only")
set(CPACK_RPM_PACKAGE_GROUP "Applications/Engineering")
set(CPACK_RPM_PACKAGE_DESCRIPTION
    "CCXVis ${PROJECT_VERSION} MVP displays CalculiX FRD contours, DAT integration-point results
and XY histories. It includes a desktop viewer, batch export commands and
four validation examples. Run ccxvis --help for usage.")
set(CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION
    /usr/share/applications /usr/share/licenses /usr/share/icons /usr/share/icons/hicolor
    /usr/share/icons/hicolor/scalable /usr/share/icons/hicolor/scalable/apps)
set(CPACK_RPM_USER_FILELIST "%license /usr/share/licenses/ccxvis/LICENSE")
# ParaView's private libvtk*.so.1 libraries have no public RPM soname provides.
# Require their owning package and ABI path. Keep normal ELF checks for Qt and glibc.
set(CPACK_RPM_SPEC_MORE_DEFINE "%global __requires_exclude ^libvtk
%global _tmppath %{_topdir}")
set(CPACK_RPM_PACKAGE_REQUIRES
    "paraview-openmpi%{?_isa}, /usr/lib64/openmpi/lib/paraview/libvtkCommonCore.so.1, qt5-qtbase-gui%{?_isa}, fontconfig")
include(CPack)
