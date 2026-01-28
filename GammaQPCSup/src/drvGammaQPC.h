// File: GammaQPCSup/src/drvGammaQPC.h
// DateTime: Wed Jan 28 11:13:18 2026
// Last checked in by: starritt
//
// Description
// GammaQPC driver, based on asynPortDriver.
// This driver supports the 4 channer QPC controllers.
//
// Copyright (c) 2017-2025 Australian Synchrotron
//
// This library is free software; you can redistribute it and/or
// modify it under the terms of the GNU Lesser General Public
// Licence as published by the Free Software Foundation; either
// version 2.1 of the Licence, or (at your option) any later version.
//
// This library is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
// Lesser General Public Licence for more details.
//
// You should have received a copy of the GNU Lesser General Public
// Licence along with this library; if not, write to the Free Software
// Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301 USA.
//
// Contact details:
// andrew.starritt@synchrotron.org.au
// 800 Blackburn Road, Clayton, Victoria 3168, Australia.
//

#ifndef DRV_GAMMA_QPC_H
#define DRV_GAMMA_QPC_H

#include <epicsThread.h>
#include <epicsTime.h>
#include <initHooks.h>
#include <shareLib.h>
#include <asynPortDriver.h>

class epicsShareClass DriverGammaQPC : public asynPortDriver {
public:

   enum Qualifiers {
      Version = 0,          // driver version
      Counter,              // cycle counter module 100 - diagnostic
      Suspend,              // I/O suspension counter - diagnostic
      Model,                // controller model
      FWVersion,            // Firmware version
      Status,               // enum/mbbi status     - channel 1 - 4
      Pressure,             // pressure measurement - channel 1 - 4
      Current,              // current measurement  - channel 1 - 4
      Voltage,              // voltage measurement  - channel 1 - 4
      PumpOn,               // turn ion pump on     - channel 1 - 4
      PumpOff,              // turn ion pump off    - channel 1 - 4
      SetAutoRestart,       // set auto restart on/off - channel 1 - 4
      GetAutoRestart,       // get auto restart status - channel 1 - 4
      NUMBER_QUALIFIERS     // must be last
   };

   explicit DriverGammaQPC (const char* portName,
                            const char* hostInfo,
                            const int mode,
                            const int address);
   ~DriverGammaQPC ();


   // Overide asynPortDriver functions needed for this driver.
   //
   asynStatus readOctet (asynUser* pasynUser, char* value, size_t maxChars,
                         size_t* nActual, int* eomReason);

   asynStatus writeUInt32Digital(asynUser *pasynUser, epicsUInt32  value, epicsUInt32 mask);
   asynStatus readUInt32Digital (asynUser* pasynUser, epicsUInt32* value, epicsUInt32 mask);

   asynStatus readInt32 (asynUser* pasynUser, epicsInt32* value);
   asynStatus readFloat64 (asynUser* pasynUser, epicsFloat64* value);

private:
   enum Constants {
      NumberChannels = 4
   };

   enum HostModes {
      hmNetwork = 0,
      hmSerial,
      NUMBER_HOST_MODES // must be last
   };

   // Read status. Related to, but different from asynStatus.
   //
   enum ResponseStatus {
      rsOkay,       // indicates read write looks good.
      rsFail,       // indicates the basic read-write failed.
      rsTryAgain    // indicates basic read-write successful, however cannot extract sensible value.
   };

   epicsUInt64 objectCheck;            // magic class number
   const HostModes hostMode;
   const int hostAddress;

   int indexList [NUMBER_QUALIFIERS];  // used by asynPortDriver
   asynUser* pIPPortAsynUser;
   const char* hostInfo;
   bool readyToGo;
   volatile bool shutdownRequested;    //
   epicsThreadId processThread;
   char threadName [80];

   // We use the same structure for general info (slot 0) and
   // channel specific info (slots 1 .. 4).
   //
   struct DeviceData {
      asynStatus ioStatus [NUMBER_QUALIFIERS];
      volatile bool channelInUse;
      bool doPumpOn;
      bool doPumpOff;
      bool doSetAutoRestartOn;
      bool doSetAutoRestartOff;
      bool doGetAutoRestartStatus;
      char model [40];
      char fwVersion [40];
      epicsUInt32 status;
      epicsUInt32 autoRestartStatus;
      epicsFloat64 pressure;
      epicsFloat64 voltage;
      epicsFloat64 current;
      epicsInt32 counter;
      epicsInt32 suspend;
   };

   DeviceData deviceData [NumberChannels + 1];

   static const char* qualifierImage (const Qualifiers qualifer);
   static void classThreadFunction(void* parm);
   static void classHookCallback (initHookState state);
   static void classShutdown (void* arg);
   static bool addressIsValid (const Qualifiers qual, const int addr);
   static int calculateCheckSum (const char* data);
   static bool checkSumIsOk (const char* data, const int checksum);

   // Returns the associated with the qualifer based on pasynUser->reason
   //
   Qualifiers getQualifier (const asynUser* pasynUser) const;
   void threadFunction ();

   void logError (const Qualifiers qualifier, const int addr,
                  const char* command, const char* response);
   void readModel ();
   void readFwVersion ();
   void setPumpOnOff (const Qualifiers qualifier, const int addr);
   void setAutoRestartOnOff (const int addr, const bool toOn);
   ResponseStatus readStatus (const int addr);
   ResponseStatus readAutoRestart (const int addr);
   ResponseStatus readFloatValue (const Qualifiers qualifier, const int addr);

   void shutdown ();

   // Common method to process both network and serial responses.
   //
   asynStatus processResponse (const char* deviceResponse,
                               const bool reponseHasData,
                               const size_t responseLength,
                               char* response,   // always zero terminated
                               bool& isOkay,
                               int& responseCode);

   asynStatus readFromNetworkDevice (const char* command,
                                     const bool reponseHasData,
                                     const size_t responseLength,
                                     char* response,   // always zero terminated
                                     bool& isOkay,
                                     int& responseCode);

   asynStatus readFromSerialDevice (const char* command,
                                    const bool reponseHasData,
                                    const size_t responseLength,
                                    char* response,   // always zero terminated
                                    bool& isOkay,
                                    int& responseCode);

   asynStatus readFromDevice (const char* command,
                              const bool reponseHasData,
                              const size_t responseLength,
                              char* response,   // always zero terminated
                              bool& isOkay,
                              int& responseCode);

   static int indexOfItem (const char* item, const char* list[]);
};

#endif // DRV_GAMMA_QPC_H
