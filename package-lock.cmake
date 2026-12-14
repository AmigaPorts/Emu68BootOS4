# CPM Package Lock
# This file should be committed to version control

# CPMLicenses.cmake
CPMDeclarePackage(CPMLicenses.cmake
  VERSION 0.0.4
  GITHUB_REPOSITORY TheLartians/CPMLicenses.cmake
)
# Common CMake additions for Amiga
CPMDeclarePackage(CMakeAmigaCommon
  GIT_TAG 1.0.9
  GITHUB_REPOSITORY AmigaPorts/cmake-amiga-common-library
)
# Public 68k device tree API
CPMDeclarePackage(devicetree.resource
  GIT_TAG 84fe330ef7a975407008ab3652f08fd4e96e0786
  GITHUB_REPOSITORY AmigaPorts/devicetree.resource
  EXCLUDE_FROM_ALL YES
)

# Public RunPPC and Super interfaces for the two halves of the loader.
CPMDeclarePackage(PowerPCSDK
  NAME PowerPCSDK
  GITHUB_REPOSITORY AmigaPorts/powerpc.library
  GIT_TAG c948035c5e9e7c9ac7da68ea9c15a2b12dca3c43
  GIT_SUBMODULES ""
  DOWNLOAD_ONLY YES
)

CPMDeclarePackage(NeptuneSDK
  NAME NeptuneSDK
  GITHUB_REPOSITORY AmigaPorts/neptune-usb-stack
  GIT_TAG 1da6ff35a9aeb9f52ad9c8baced90ef2e11b090e
  GIT_SUBMODULES ""
  DOWNLOAD_ONLY YES
)
