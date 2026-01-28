#!../../bin/linux-x86_64/GammaQPCTest
  
# File: iocBoot/iocGammaQPCTest/st.cmd
# DateTime: Wed Jan 28 11:13:18 2026
# Last checked in by: starritt
#
  
## You may have to change GammaQPCTest to something else
## everywhere it appears in this file
  
< envPaths
  
cd ${TOP}
  
## Register all support components
dbLoadDatabase("dbd/GammaQPCTest.dbd",0,0)
GammaQPCTest_registerRecordDeviceDriver(pdbbase)
  
# < iocBoot/${IOC}/some_command.cmd
  
# Fire up the IP Asyn driver and connect to device
# 1. Asyn port name
# 2. name/ip addr and port  (latter is 23 for network connection)
# 3. mode: 0 - network, 1 - serial via moxa, 2 predefined network
# 4. address: - only applies to serial. By convension is 5.
#
GammaQPCConfigure ("QPC02", "MAXWELL:4005", 0, 0)
GammaQPCConfigure ("QPC03", "MAXWELL:4006", 1, 5)
  
## Load record instances
#
dbLoadTemplate ("db/gamma_qpc_test.substitutions")
  
cd ${TOP}/iocBoot/${IOC}
iocInit()
  
#dbl
  
# Turn on low level trace
#
#asynSetTraceMask  ("QPC01_GAMMA_QPC_IP_PORT",-1,0x9)
#asynSetTraceIOMask("QPC01_GAMMA_QPC_IP_PORT",-1,0x2)
#asynSetTraceMask  ("QPC01_GAMMA_QPC_IP_PORT",-1,0x9)
#asynSetTraceIOMask("QPC01_GAMMA_QPC_IP_PORT",-1,0x2)
  
# end
