# File: GammaQPCSup/src/Makefile
# DateTime: Wed Jan 28 11:13:18 2026
# Last checked in by: starritt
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
