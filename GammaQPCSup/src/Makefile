# $File: //ASP/tec/vac/gammaQPC/trunk/GammaQPCSup/src/Makefile $
# $Revision: #1 $
# $DateTime: 2018/07/12 16:29:57 $
# Last checked in by: $Author: starritt $
#

TOP=../..
include $(TOP)/configure/CONFIG
#=======================================

# Build drvGammaQPC as a library for an IOC:
LIBRARY_IOC += drvGammaQPC

# Library Source files
#
drvGammaQPC_SRCS += drvGammaQPC.cpp

# Link with the asyn and base libraries
#
drvGammaQPC_LIBS += asyn
drvGammaQPC_LIBS += $(EPICS_BASE_IOC_LIBS)

# Install .dbd and .db files
DBD += drvGammaQPC.dbd

#=======================================
include $(TOP)/configure/RULES

# end
