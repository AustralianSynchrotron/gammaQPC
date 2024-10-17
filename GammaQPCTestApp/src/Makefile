# $File: //ASP/tec/vac/gammaQPC/trunk/GammaQPCTestApp/src/Makefile $
# $Revision: #1 $
# $DateTime: 2018/07/12 16:29:57 $
# Last checked in by: $Author: starritt $

TOP=../..

include $(TOP)/configure/CONFIG
#----------------------------------------
#  ADD MACRO DEFINITIONS AFTER THIS LINE
#=============================

#=============================
# Build the IOC application

PROD_IOC = GammaQPCTest
# GammaQPCTest.dbd will be created and installed
DBD += GammaQPCTest.dbd

# GammaQPCTest.dbd will be made up from these files:
GammaQPCTest_DBD += base.dbd

# Include dbd files from all support applications:
#
GammaQPCTest_DBD += asyn.dbd
GammaQPCTest_DBD += drvAsynIPPort.dbd
GammaQPCTest_DBD += drvAsynSerialPort.dbd
GammaQPCTest_DBD += drvGammaQPC.dbd

# Add all the support libraries needed by this IOC
#
GammaQPCTest_LIBS += asyn
GammaQPCTest_LIBS += drvGammaQPC

# GammaQPCTest_registerRecordDeviceDriver.cpp derives from GammaQPCTest.dbd
GammaQPCTest_SRCS += GammaQPCTest_registerRecordDeviceDriver.cpp

# Build the main IOC entry point on workstation OSs.
GammaQPCTest_SRCS_DEFAULT += GammaQPCTestMain.cpp
GammaQPCTest_SRCS_vxWorks += -nil-

# Add support from base/src/vxWorks if needed
#GammaQPCTest_OBJS_vxWorks += $(EPICS_BASE_BIN)/vxComLibrary

# Finally link to the EPICS Base libraries
GammaQPCTest_LIBS += $(EPICS_BASE_IOC_LIBS)

#===========================

include $(TOP)/configure/RULES
#----------------------------------------
#  ADD RULES AFTER THIS LINE

# end
