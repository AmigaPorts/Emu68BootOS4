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
  GIT_TAG 1ac2bbe29a1d318e8d32ecc0bc9fde1f7e5245bd
  GITHUB_REPOSITORY AmigaPorts/devicetree.resource
  EXCLUDE_FROM_ALL YES
)

# Public RunPPC and Super interfaces for the two halves of the loader.
CPMDeclarePackage(PowerPCSDK
  NAME PowerPCSDK
  GITHUB_REPOSITORY michalsc/powerpc.library
  GIT_TAG 65a35378e26111dbb28f9268b54925c5633ed2b6
  GIT_SUBMODULES ""
  DOWNLOAD_ONLY YES
)
