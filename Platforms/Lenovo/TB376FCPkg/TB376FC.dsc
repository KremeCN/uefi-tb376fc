# SPDX-License-Identifier: BSD-2-Clause-Patent
[Defines]
  PLATFORM_NAME = TB376FC
  PLATFORM_GUID = 067F391A-82E5-4CB6-A972-376FC0010067
  PLATFORM_VERSION = 0.1
  DSC_SPECIFICATION = 0x0001001B
  OUTPUT_DIRECTORY = Build/TB376FC
  SUPPORTED_ARCHITECTURES = AARCH64
  BUILD_TARGETS = RELEASE
  SKUID_IDENTIFIER = DEFAULT
  FLASH_DEFINITION = Platforms/Lenovo/TB376FCPkg/TB376FC.fdf

!include MdePkg/MdeLibs.dsc.inc

[LibraryClasses]
  BaseLib|MdePkg/Library/BaseLib/BaseLib.inf
  BaseMemoryLib|MdePkg/Library/BaseMemoryLib/BaseMemoryLib.inf
  DebugLib|MdePkg/Library/BaseDebugLibNull/BaseDebugLibNull.inf
  PcdLib|MdePkg/Library/BasePcdLibNull/BasePcdLibNull.inf
  PrintLib|MdePkg/Library/BasePrintLib/BasePrintLib.inf
  IoLib|MdePkg/Library/BaseIoLibIntrinsic/BaseIoLibIntrinsic.inf
  CacheMaintenanceLib|ArmPkg/Library/ArmCacheMaintenanceLib/ArmCacheMaintenanceLib.inf
  SynchronizationLib|MdePkg/Library/BaseSynchronizationLib/BaseSynchronizationLib.inf
  DxeCoreEntryPoint|Platforms/Lenovo/TB376FCPkg/DxeCoreEntry.inf
  PeCoffLib|MdePkg/Library/BasePeCoffLib/BasePeCoffLib.inf
  PeCoffGetEntryPointLib|MdePkg/Library/BasePeCoffGetEntryPointLib/BasePeCoffGetEntryPointLib.inf
  PeCoffExtraActionLib|MdePkg/Library/BasePeCoffExtraActionLibNull/BasePeCoffExtraActionLibNull.inf
  UefiRuntimeServicesTableLib|MdePkg/Library/UefiRuntimeServicesTableLib/UefiRuntimeServicesTableLib.inf
  UefiBootServicesTableLib|MdePkg/Library/UefiBootServicesTableLib/UefiBootServicesTableLib.inf
  UefiLib|MdePkg/Library/UefiLib/UefiLib.inf
  UefiDecompressLib|MdePkg/Library/BaseUefiDecompressLib/BaseUefiDecompressLib.inf
  DevicePathLib|MdePkg/Library/UefiDevicePathLib/UefiDevicePathLib.inf
  DxeServicesLib|MdePkg/Library/DxeServicesLib/DxeServicesLib.inf
  DxeServicesTableLib|MdePkg/Library/DxeServicesTableLib/DxeServicesTableLib.inf
  ReportStatusCodeLib|MdePkg/Library/BaseReportStatusCodeLibNull/BaseReportStatusCodeLibNull.inf
  PerformanceLib|MdePkg/Library/BasePerformanceLibNull/BasePerformanceLibNull.inf
  DebugAgentLib|MdeModulePkg/Library/DebugAgentLibNull/DebugAgentLibNull.inf
  CpuExceptionHandlerLib|Platforms/Lenovo/TB376FCPkg/CpuExceptionLib.inf
  ImagePropertiesRecordLib|MdeModulePkg/Library/ImagePropertiesRecordLib/ImagePropertiesRecordLib.inf
  DxeMemoryProtectionHobLib|MdeModulePkg/Library/MemoryProtectionHobLib/DxeMemoryProtectionHobLib.inf
  SafeIntLib|MdePkg/Library/BaseSafeIntLib/BaseSafeIntLib.inf
  OrderedCollectionLib|MdePkg/Library/BaseOrderedCollectionRedBlackTreeLib/BaseOrderedCollectionRedBlackTreeLib.inf
  HobLib|MdePkg/Library/DxeHobLib/DxeHobLib.inf
  MemoryAllocationLib|MdePkg/Library/UefiMemoryAllocationLib/UefiMemoryAllocationLib.inf
  ExtractGuidedSectionLib|MdePkg/Library/DxeExtractGuidedSectionLib/DxeExtractGuidedSectionLib.inf
  FdtLib|MdePkg/Library/BaseFdtLib/BaseFdtLib.inf
  GptLib|MdeModulePkg/Library/GptLib/GptLib.inf
  SerialPortLib|MdePkg/Library/BaseSerialPortLibNull/BaseSerialPortLibNull.inf

  ArmLib|MdePkg/Library/ArmLib/ArmBaseLib.inf
  ArmMmuLib|UefiCpuPkg/Library/ArmMmuLib/ArmMmuBaseLib.inf
  ArmGenericTimerCounterLib|ArmPkg/Library/ArmGenericTimerVirtCounterLib/ArmGenericTimerVirtCounterLib.inf
  TimerLib|ArmPkg/Library/ArmArchTimerLib/ArmArchTimerLib.inf
  UniXNULib|UniXNUPkg/Library/UniXNULib/UniXNULib.inf
  UefiDriverEntryPoint|MdePkg/Library/UefiDriverEntryPoint/UefiDriverEntryPoint.inf
  UefiApplicationEntryPoint|MdePkg/Library/UefiApplicationEntryPoint/UefiApplicationEntryPoint.inf
  UefiRuntimeLib|MdePkg/Library/UefiRuntimeLib/UefiRuntimeLib.inf
  TpmMeasurementLib|MdeModulePkg/Library/TpmMeasurementLibNull/TpmMeasurementLibNull.inf
  AuthVariableLib|MdeModulePkg/Library/AuthVariableLibNull/AuthVariableLibNull.inf
  VarCheckLib|MdeModulePkg/Library/VarCheckLib/VarCheckLib.inf
  VariableFlashInfoLib|MdeModulePkg/Library/BaseVariableFlashInfoLib/BaseVariableFlashInfoLib.inf
  VariablePolicyLib|MdeModulePkg/Library/VariablePolicyLib/VariablePolicyLibRuntimeDxe.inf
  VariablePolicyHelperLib|MdeModulePkg/Library/VariablePolicyHelperLib/VariablePolicyHelperLib.inf
  MemoryTypeInfoSecVarCheckLib|MdeModulePkg/Library/MemoryTypeInfoSecVarCheckLib/MemoryTypeInfoSecVarCheckLib.inf
  SecurityLockAuditLib|MdeModulePkg/Library/SecurityLockAuditLibNull/SecurityLockAuditLibNull.inf
  DeviceStateLib|MdeModulePkg/Library/DeviceStateLib/DeviceStateLib.inf

[PcdsFixedAtBuild]
  gEfiMdeModulePkgTokenSpaceGuid.PcdEmuVariableNvModeEnable|TRUE
  gEfiMdeModulePkgTokenSpaceGuid.PcdEmuVariableNvStoreReserved|0
  gArmTokenSpaceGuid.PcdGicDistributorBase|0x17100000
  gArmTokenSpaceGuid.PcdGicRedistributorsBase|0x17180000
  gArmTokenSpaceGuid.PcdGicIrsConfigFrameBase|0x0
  gEmbeddedTokenSpaceGuid.PcdTimerPeriod|100000
  gArmTokenSpaceGuid.PcdArmArchTimerVirtIntrNum|27
  gArmTokenSpaceGuid.PcdArmArchTimerHypIntrNum|0
  gArmTokenSpaceGuid.PcdArmArchTimerSecIntrNum|29
  gArmTokenSpaceGuid.PcdArmArchTimerIntrNum|30
  gUniXNUPkgTokenSpaceGuid.PcdUniXNUDeviceModel|"TB376FC"
  gUniXNUPkgTokenSpaceGuid.PcdUniXNUZBootExcludeLo|0x8c0000000
  gUniXNUPkgTokenSpaceGuid.PcdUniXNUZBootExcludeHi|0x9c0004000

[PcdsFeatureFlag]
  gEfiMdeModulePkgTokenSpaceGuid.PcdDxeRamSafeExit|TRUE
  gArmTokenSpaceGuid.PcdRemapUnusedMemoryNx|FALSE
  gEfiMdeModulePkgTokenSpaceGuid.PcdUnicodeCollation2Support|TRUE

[BuildOptions]
  CLANGDWARF:*_*_AARCH64_CC_FLAGS = -mgeneral-regs-only -fno-merge-all-constants -Wno-tautological-constant-out-of-range-compare
  CLANGDWARF:*_*_AARCH64_DLINK_FLAGS = -Wl,-O0

[Components]
  MdeModulePkg/Core/Dxe/DxeMain.inf {
    <BuildOptions>
      CLANGDWARF:*_*_AARCH64_CC_FLAGS = -DTB376FC_POST_DISPATCH_DISPLAY=1
    <LibraryClasses>
      DxeCoreEntryPoint|Platforms/Lenovo/TB376FCPkg/DxeCoreEntry.inf
      HobLib|MdePkg/Library/DxeCoreHobLib/DxeCoreHobLib.inf
      MemoryAllocationLib|MdeModulePkg/Library/DxeCoreMemoryAllocationLib/DxeCoreMemoryAllocationLib.inf
  }
  ArmPkg/Drivers/CpuDxe/CpuDxe.inf
  ArmPkg/Drivers/ArmGicDxe/ArmGicV3Dxe.inf
  ArmPkg/Drivers/TimerDxe/TimerDxe.inf
  EmbeddedPkg/MetronomeDxe/MetronomeDxe.inf
  MdeModulePkg/Universal/WatchdogTimerDxe/WatchdogTimer.inf
  Platforms/Lenovo/TB376FCPkg/GopConsoleDxe.inf
  Platforms/Lenovo/TB376FCPkg/RamSecurity.inf
  MdeModulePkg/Core/RuntimeDxe/RuntimeDxe.inf
  MdeModulePkg/Universal/Variable/RuntimeDxe/VariableRuntimeDxe.inf
  Platforms/Lenovo/TB376FCPkg/PsciResetDxe.inf
  Platforms/Lenovo/TB376FCPkg/SpmiKeypadDxe.inf
  Platforms/Lenovo/TB376FCPkg/InspectorPluginDxe.inf
  DarwinBootPkg/Driver/DarwinBoot.inf {
    <BuildOptions>
      CLANGDWARF:*_*_AARCH64_CC_FLAGS = -Wno-sign-compare -Wno-unused-parameter
  }
  UniXNUPkg/Driver/UniXNURamDiskDxe/UniXNURamDiskDxe.inf {
    <BuildOptions>
      CLANGDWARF:*_*_AARCH64_CC_FLAGS = -Wno-sign-compare -Wno-unused-parameter
  }
  Platforms/Lenovo/TB376FCPkg/TrailingPayloadDiskDxe.inf
  MdeModulePkg/Universal/Disk/DiskIoDxe/DiskIoDxe.inf
  MdeModulePkg/Universal/Disk/PartitionDxe/PartitionDxe.inf
  MdeModulePkg/Universal/Disk/UnicodeCollation/EnglishDxe/EnglishDxe.inf
  FatPkg/EnhancedFatDxe/Fat.inf
  Platforms/Lenovo/TB376FCPkg/RamWitness.inf
  Platforms/Lenovo/TB376FCPkg/OfflineApp.inf
  Platforms/Lenovo/TB376FCPkg/OfflineLauncher.inf
  Platforms/Lenovo/TB376FCPkg/HighDramWindowDxe.inf {
    <BuildOptions>
      CLANGDWARF:*_*_AARCH64_CC_FLAGS = -DTB376FC_STAGE6_WINDOW_DEFAULT_LENGTH=0x120000000ULL
  }
  UniXNUPkg/Application/UniXNU/UniXNU.inf {
    <BuildOptions>
      CLANGDWARF:*_*_AARCH64_CC_FLAGS = -Wno-sign-compare -Wno-unused-parameter
  }
  Platforms/Lenovo/TB376FCPkg/GopCpuSec.inf {
    <BuildOptions>
!ifdef MINIMAL_SEC_CONTRACT_BUILD
      CLANGDWARF:*_*_AARCH64_PP_FLAGS = -DMINIMAL_SEC_CONTRACT_BUILD -I$(WORKSPACE)/Build/TB376FC/Contract
!endif
      CLANGDWARF:*_*_AARCH64_DLINK2_FLAGS == -Wl,--script=$(WORKSPACE)/Platforms/Lenovo/TB376FCPkg/MinimalSec.lds -Wl,--defsym=PECOFF_HEADER_SIZE=0x228
    <LibraryClasses>
      ArmLib|MdePkg/Library/ArmLib/ArmBaseLib.inf
      ArmMmuLib|UefiCpuPkg/Library/ArmMmuLib/ArmMmuBaseLib.inf
      HobLib|EmbeddedPkg/Library/PrePiHobLib/PrePiHobLib.inf
      MemoryAllocationLib|EmbeddedPkg/Library/PrePiMemoryAllocationLib/PrePiMemoryAllocationLib.inf
      PrePiHobListPointerLib|ArmPlatformPkg/Library/PrePiHobListPointerLib/PrePiHobListPointerLib.inf
      PrePiLib|EmbeddedPkg/Library/PrePiLib/PrePiLib.inf
      ExtractGuidedSectionLib|EmbeddedPkg/Library/PrePiExtractGuidedSectionLib/PrePiExtractGuidedSectionLib.inf
      SerialPortLib|MdePkg/Library/BaseSerialPortLibNull/BaseSerialPortLibNull.inf
      TimerLib|MdePkg/Library/BaseTimerLibNullTemplate/BaseTimerLibNullTemplate.inf
  }
