// File: GammaQPCSup/src/drvGammaQPC.cpp
// DateTime: Wed Jan 28 11:13:18 2026
// Last checked in by: starritt
//
// Description
// GammaQPC driver, based on asynPortDriver.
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


#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <errlog.h>
#include <epicsExit.h>
#include <epicsExport.h>
#include <epicsString.h>
#include <epicsTime.h>
#include <iocsh.h>

#include <asynPortDriver.h>
#include <asynOctetSyncIO.h>
#include <drvAsynIPPort.h>

#define epicsExportSharedSymbols
#include "drvGammaQPC.h"

//==============================================================================
// Useful type neutral numerical macro fuctions.
//
#define ABS(a)             ((a) >= 0  ? (a) : -(a))
#define MIN(a, b)          ((a) <= (b) ? (a) : (b))
#define MAX(a, b)          ((a) >= (b) ? (a) : (b))
#define LIMIT(x,low,high)  (MAX(low, MIN(x, high)))

// Calculates number of items in an array
//
#define ARRAY_LENGTH(xx)   ((int) (sizeof (xx) /sizeof (xx [0])))

#define OBJECT_CHECK       0xAC00FA49F843686F

//==============================================================================
//
static const char* driver_version = "2.4.1";


// MUST be consistent with enum Qualifiers type out of DriverGammaQPC (in drvGammaQPC.h)
//
struct QualifierDefinitions {
   asynParamType type;
   const char* name;    // qualifier name
   const char* command;
   const char* pattern;
};

// This table must be consistent with the Qualifiers enum type defined in the header file.
// Note: we append an exta %d number to Pressure, Current and Voltage - see readFloatValue
// method for details (approx line 1078).
//
static const QualifierDefinitions qualifierList [DriverGammaQPC::NUMBER_QUALIFIERS] = {
   {asynParamOctet,           "DRIVER_VERSION",   "",            ""            }, // Version
   {asynParamInt32,           "COUNTER",          "",            ""            }, // Counter
   {asynParamInt32,           "SUSPEND",          "",            ""            }, // Suspend
   {asynParamOctet,           "MODEL",            "01",          "%s"          }, // Model
   {asynParamOctet,           "FWVERSION",        "02",          "%s"          }, // FWVersion
   {asynParamUInt32Digital,   "STATUS",           "0D %02d",     "%s %d"       }, // Status
   {asynParamFloat64,         "PRESSURE",         "0B %02d",     "%le MBAR %d" }, // Pressure
   {asynParamFloat64,         "CURRENT",          "0A %02d",     "%le AMPS %d" }, // Current
   {asynParamFloat64,         "VOLTAGE",          "0C %02d",     "%le %d"      }, // Voltage
   {asynParamUInt32Digital,   "PUMPON",           "37 %02d",     "%s"          }, // PumpOn
   {asynParamUInt32Digital,   "PUMPOFF",          "38 %02d",     "%s"          }, // PumpOff
   {asynParamUInt32Digital,   "SETAUTORS",        "33 %02d, %c", "%s"          }, // Set AutoRestart
   {asynParamUInt32Digital,   "GETAUTORS",        "34 %02d",     "%s %s"       }  // Get AutoRestart
};

// Supported interrupts (future enhancement).
//
static const int interruptMask =
      asynOctetMask | asynUInt32DigitalMask |
      asynInt32Mask | asynFloat64Mask;

// Any interrupt must also have an interface.
//
static const int interfaceMask = interruptMask | asynDrvUserMask;

// We use own IO thread, so no need to include ASYN_CANBLOCK
//
static const int asynFlags = ASYN_MULTIDEVICE;

// Assuming same strings as MPC - these need to be confirmed.
// Must be consistant with the status mbbi record.
//
static const char* channelStatusList[] = {
   "",               // 0  - place holder value - used for Unknown
   "WAITING",        // 1  - waiting
   "STANDBY",        // 2  - standby
   "SAFE-CONN",      // 3  - safe
   "RUNNING",        // 4  - running
   "COOL",           // 5  - cool down
   "PUMP",           // 6  - error
   "INTERLOCK",      // 7  - interlock
   "SHUT",           // 8  - shutdown
   "CALIBRATION",    // 9  - calibration
   NULL              // end of list
};

static const char* autoRestartStatusList[] = {
   "",               // 0  - place holder value - used for Unknown
   "NO",             // 1  - auto restart off
   "YES",            // 2  - auto restart on
   NULL              // end of list
};

static volatile bool iocInitComplete = false;

// More constants
//
enum InternalConstants {
   UNKNOWN_STATUS = 0,
   CMD_BUF_SIZE = 80,
   RES_BUF_SIZE = 80
};


//------------------------------------------------------------------------------
// Macro function, checks if the driver has been sucessfully initilaised.
//
#define ASSERT_INITIALISED   {                                              \
   if (this->readyToGo != true) {                                           \
      errlogPrintf ("DriverGammaQPC:Not initalised\n");                     \
      return asynError;                                                     \
   }                                                                        \
}


//==============================================================================
// We use the deprecated form to allow use by older versions of ASYN
//
DriverGammaQPC::DriverGammaQPC (const char* portNameIn,
                                const char* hostInfoIn,
                                const int hostmodeIn,
                                const int addressIn) :
   asynPortDriver (portNameIn,          //
                   NumberChannels + 1,  // max address, - we use address 1 .. N
                   interfaceMask,       //
                   interruptMask,       //
                   asynFlags,           //
                   1,                   // Autoconnect
                   0,                   // Default priority
                   0),                  // Default stack size

   objectCheck (OBJECT_CHECK),
   hostMode (HostModes(hostmodeIn)),
   hostAddress (addressIn & 255)        // belts 'n' braces
{
   asynStatus status;
   char ipPortName [128];

   // This is set true if and only if we reach on of constructor.
   //
   this->readyToGo = false;

   // Set not requested until we know otherwise.
   //
   this->shutdownRequested = false;

   // Some common items apply to address 0 only while channel specific
   // items apply to addresses 1 to 4. We treat all the same here.
   //
   for (int addr = 0; addr <= NumberChannels; addr++) {
      DeviceData* devData = &this->deviceData [addr];

      devData->channelInUse = false;
      devData->doPumpOn = false;
      devData->doPumpOff = false;
      devData->doSetAutoRestartOn = false;
      devData->doSetAutoRestartOff = false;
      devData->doGetAutoRestartStatus = true;

      devData->status = 0;
      devData->autoRestartStatus = 0;

      for (int j = 0; j < ARRAY_LENGTH (devData->ioStatus); j++) {
         devData->ioStatus[j] = asynError;
      }
   }

   // Save input parameters
   //
   this->hostInfo = epicsStrDup (hostInfoIn);

   if (hostmodeIn < 0 || hostmodeIn >= NUMBER_HOST_MODES) {
      errlogPrintf ("%s:%s Invalid host mode %d\n",
                    __FUNCTION__, portNameIn, hostmodeIn);
      return;
   }

   // Set up asyn parameters.
   //
   for (int j = 0; j < ARRAY_LENGTH (qualifierList); j++) {
      status = this->createParam (qualifierList[j].name,
                                  qualifierList[j].type,
                                  &this->indexList[j]);
   }

   // Create an associated IP port_name.
   //
   snprintf (ipPortName, sizeof (ipPortName), "%s_GAMMA_QPC_IP_PORT", this->portName);
   int s = drvAsynIPPortConfigure (ipPortName, this->hostInfo, 0, 0, 0);
   if (s < 0) {
      printf ("Connection failed (%s, %s) \n", this->portName, this->hostInfo);
      return;
   }

   // Connect to asyn port on which the controller has been connected.
   // Address fixed at zero, drvInfo is null.
   //
   status = pasynOctetSyncIO->connect
            (ipPortName, 0, &this->pIPPortAsynUser, NULL);

   if (status != asynSuccess) {
      errlogPrintf ("%s: can't connect to host port %s, status=%d\n",
                    __FUNCTION__, ipPortName, status);
      return;
   }

   // Create thread name - also used as error/info message qualifier.
   //
   snprintf (this->threadName, sizeof (this->threadName),
             "DriverGammaQPC_%s", this->portName);

   // else configureDevice reports own errors. Also we allow initialisation
   // to continue, with the option to re-attempt configuration at run time.

   // Start thread that reads data from the card
   //
   this->processThread = epicsThreadMustCreate
                         (this->threadName, epicsThreadPriorityMedium,
                          epicsThreadGetStackSize(epicsThreadStackMedium),
                          DriverGammaQPC::classThreadFunction, this);

   if (!this->processThread) {
      errlogPrintf ("Failed to create thread %s", this->threadName);
      return;
   }

   // Register for hook states and epics exit callbacks.
   // Note: shutdown is a static function so we must pass 'this' as a parameter.
   //
   initHookRegister (DriverGammaQPC::classHookCallback);
   epicsAtExit(DriverGammaQPC::classShutdown, this);

   this->readyToGo = true;
}

//------------------------------------------------------------------------------
//
DriverGammaQPC::~DriverGammaQPC ()
{
   this->objectCheck = 0;
}


//==============================================================================
// Override functions
//==============================================================================
//
asynStatus DriverGammaQPC::readOctet (asynUser* pasynUser,
                                      char* value, size_t maxChars,
                                      size_t* nActual, int*)
{
   
   const Qualifiers qualifier = this->getQualifier (pasynUser);

   int addr;
   this->getAddress (pasynUser, &addr);

   if (!this->addressIsValid (qualifier, addr)) {
      return asynError;
   }

   DeviceData* devData = &this->deviceData [addr];

   asynStatus status = asynSuccess;        // hypothesize okay

   switch (qualifier) {

      case Version:
         *nActual = snprintf (value, maxChars, "%s", driver_version);
         break;

      case Model:
         ASSERT_INITIALISED;
         status = devData->ioStatus [qualifier];
         if (status == asynSuccess) {
            *nActual = snprintf (value, maxChars, "%s", devData->model);
         }
         break;

      case FWVersion:
         ASSERT_INITIALISED;
         status = devData->ioStatus [qualifier];
         if (status == asynSuccess) {
            *nActual = snprintf (value, maxChars, "%s", devData->fwVersion);
         }
         break;

      default:
         errlogPrintf ("%s: %s Unexpected qualifier (%s)\n",
                       __FUNCTION__, this->portName,
                       this->qualifierImage (qualifier));
         status = asynError;
         break;
   }

   return status;

}

//------------------------------------------------------------------------------
//
asynStatus DriverGammaQPC::writeUInt32Digital (asynUser *pasynUser, epicsUInt32  value,
                                               epicsUInt32 mask)
{
   const Qualifiers qualifier = this->getQualifier (pasynUser);

   // Did we successfully initialise?
   //
   ASSERT_INITIALISED;

   int addr;
   this->getAddress (pasynUser, &addr);

   if (!this->addressIsValid (qualifier, addr)) {
      return asynError;
   }

   DeviceData* devData = &this->deviceData [addr];
   devData->channelInUse = true;

   asynStatus status = asynSuccess;        // hypothesize okay

   switch (qualifier) {

      case PumpOn:
         // Only turn pumps on when value is (or transitions to) 1.
         //
         if ((value & mask) == 1) {
            // Add channel address to the basic command.
            //
            devData->doPumpOn = true;
         }
         break;

      case PumpOff:
         // Only turn pumps off when value is (or transitions to) 1.
         //
         if ((value & mask) == 1) {
            // Add channel address to the basic command.
            //
            devData->doPumpOff = true;
         }
         break;

      case SetAutoRestart:
         // The same command is used for both on and off.
         //
         if ((value & mask) == 1) {
            devData->doSetAutoRestartOn = true;
         } else {
            devData->doSetAutoRestartOff = true;
         }
         break;

      default:
         errlogPrintf ("%s: %s Unexpected qualifier (%s)\n",
                       __FUNCTION__, this->portName,
                       this->qualifierImage (qualifier));
         status = asynError;
         break;
   }

   return status;
}

//------------------------------------------------------------------------------
//
asynStatus DriverGammaQPC::readUInt32Digital (asynUser* pasynUser, epicsUInt32* value,
                                              epicsUInt32 mask)
{
   const Qualifiers qualifier = this->getQualifier (pasynUser);

   // Did we successfully initialise?
   //
   ASSERT_INITIALISED;

   int addr;
   this->getAddress (pasynUser, &addr);

   if (!this->addressIsValid (qualifier, addr)) {
      return asynError;
   }

   DeviceData* devData = &this->deviceData [addr];
   devData->channelInUse = true;

   asynStatus status = asynSuccess;        // hypothesize okay

   switch (qualifier) {

      case PumpOn:
      case PumpOff:
      case SetAutoRestart:
         // ASYN reads set points on IOC start up.
         //
         *value = 0;
         break;

      case GetAutoRestart:
         status = devData->ioStatus [qualifier];
         if (status == asynSuccess) {
            *value = devData->autoRestartStatus & mask;
         }
         break;

      case Status:
         status = devData->ioStatus [qualifier];
         if (status == asynSuccess) {
            *value = devData->status & mask;
         }
         break;

      default:
         errlogPrintf ("%s: %s Unexpected qualifier (%s)\n",
                       __FUNCTION__, this->portName,
                       this->qualifierImage (qualifier));
         status = asynError;
         break;
   }

   return status;
}

//------------------------------------------------------------------------------
//
asynStatus DriverGammaQPC::readInt32 (asynUser* pasynUser, epicsInt32* value)
{
   const Qualifiers qualifier = this->getQualifier (pasynUser);

   // Did we successfully initialise?
   //
   ASSERT_INITIALISED;

   int addr;
   this->getAddress (pasynUser, &addr);

   if (!this->addressIsValid (qualifier, addr)) {
      return asynError;
   }

   DeviceData* devData = &this->deviceData [addr];
   devData->channelInUse = true;

   asynStatus status = asynSuccess;        // hypothesize okay

   switch (qualifier) {
      case Counter:
         status = devData->ioStatus [qualifier];
         if (status == asynSuccess) {
            *value = devData->counter;
         }
         break;

      case Suspend:
         status = devData->ioStatus [qualifier];
         if (status == asynSuccess) {
            *value = devData->suspend;
         }
         break;

      default:
         errlogPrintf ("%s: %s Unexpected qualifier (%s)\n",
                       __FUNCTION__, this->portName,
                       this->qualifierImage (qualifier));
         status = asynError;
         break;
   }

   return status;
}

//------------------------------------------------------------------------------
//
asynStatus DriverGammaQPC::readFloat64 (asynUser* pasynUser, epicsFloat64* value)
{
   const Qualifiers qualifier = this->getQualifier (pasynUser);

   // Did we successfully initialise?
   //
   ASSERT_INITIALISED;

   int addr;
   this->getAddress (pasynUser, &addr);

   if (!this->addressIsValid (qualifier, addr)) {
      return asynError;
   }

   DeviceData* devData = &this->deviceData [addr];
   devData->channelInUse = true;

   asynStatus status = asynSuccess;        // hypothesize okay

   switch (qualifier) {
      case Pressure:
         status = devData->ioStatus [qualifier];
         if (status == asynSuccess) {
            *value = devData->pressure;
         }
         break;

      case Current:
         status = devData->ioStatus [qualifier];
         if (status == asynSuccess) {
            *value = devData->current;
         }
         break;

      case Voltage:
         status = devData->ioStatus [qualifier];
         if (status == asynSuccess) {
            *value = devData->voltage;
         }
         break;

      default:
         errlogPrintf ("%s: %s Unexpected qualifier (%s)\n",
                       __FUNCTION__, this->portName,
                       this->qualifierImage (qualifier));
         status = asynError;
         break;
   }

   return status;
}


//==============================================================================
// Support functions
//==============================================================================
//
// Now left with something like "OK 00 1.23E-7 TORR"
// i.e. status (OK or ER), response code (typicall 00) and reponse data.
//
asynStatus DriverGammaQPC::processResponse (const char* deviceResponse,
                                            const bool reponseHasData,
                                            const size_t responseSize,
                                            char* userResponse,   // always zero terminated
                                            bool& isOkay,
                                            int& responseCode)
{
   char responseStatus [4] = "";
   char responseData [RES_BUF_SIZE] = "";

   // Empty responseData before calling sscanf - no trailing 0 appended.
   //
   for (int j = 0; j < ARRAY_LENGTH (responseData); j++) responseData [j] = 0;

   int n = sscanf (deviceResponse, "%2c %02d %79c", responseStatus, &responseCode, responseData);

   // Commands, like turn pump on, just return "OK 00"
   //
   if ((reponseHasData && (n != 3)) || (!reponseHasData && (n != 2))) return asynError;

   isOkay = strncmp (responseStatus, "OK", 2) == 0;

   if (reponseHasData) {
      snprintf (userResponse, responseSize, "%s", responseData);
   }

   return asynSuccess;
}

//------------------------------------------------------------------------------
//
asynStatus DriverGammaQPC::readFromNetworkDevice (const char* userCommand,
                                                  const bool reponseHasData,
                                                  const size_t responseSize,
                                                  char* userResponse,
                                                  bool& isOkay,
                                                  int& responseCode)
{
   static const double timeout = 0.75;

   asynStatus status = asynError;
   size_t nbytesOut;
   size_t nbytesIn;
   int eomReason;
   char command [CMD_BUF_SIZE];
   char responseBuffer [RES_BUF_SIZE];

   // Ensure not erroneous
   //
   isOkay = false;
   responseCode = 0;

   // Set the response end of string.
   // Technically "\r\r\n>", but eos limited to 2 chars.
   //
   status = pasynOctetSyncIO->setInputEos (this->pIPPortAsynUser, "\r\r", 1);

   if (status != 0) {
      errlogPrintf ("%s: can't set serial port %s eos, status=%d\n",
                    __FUNCTION__, this->portName, status);
      return asynError;
   }


   // Form the full command sent to the device.
   //
   snprintf (command, sizeof (command), "cmd %s\r", userCommand);

   pasynOctetSyncIO->flush (this->pIPPortAsynUser);
   status = pasynOctetSyncIO->writeRead
            (this->pIPPortAsynUser, command, strlen (command),
             responseBuffer, sizeof (responseBuffer) - 1, timeout,
             &nbytesOut, &nbytesIn, &eomReason);

   if (status != asynSuccess) return status;

   // Ensure the response is zero terminated.
   //
   if (nbytesIn >= sizeof (responseBuffer)) {
      nbytesIn = sizeof (responseBuffer) - 1;
   }
   responseBuffer [nbytesIn] = '\0';

   char* response = &responseBuffer [0];
   int len = strlen (response);

   // Belts 'n' braces.
   // Strip off leading cr and lf  stragglers and leading ">" prompt.
   //
   while ((len > 0) &&
          (response[0] == '>' || response [0] == '\r' || response [0] == '\n')) {
      response++;
      len--;
   }

   // Strip off trailing cr and lf.
   //
   while ((len > 0) &&
          (response[len - 1] == '\r' || response [len - 1] == '\n')) {
      response [len - 1] = '\0';
      len--;
   }

   // Now left with something like "OK 00 1.23E-7 TORR"
   // i.e. status (OK or ER), response code (typicall 00) and reponse data.
   //
   // Use common handling method from here.
   //
   status = processResponse (response, reponseHasData, responseSize,
                             userResponse, isOkay, responseCode);
   return status;
}

//------------------------------------------------------------------------------
//
asynStatus DriverGammaQPC::readFromSerialDevice (const char* userCommand,
                                                 const bool reponseHasData,
                                                 const size_t responseSize,
                                                 char* userResponse,   // always zero terminated
                                                 bool& isOkay,
                                                 int& responseCode)
{
   static const double timeout = 0.75;

   asynStatus status = asynError;
   int checkSum;
   size_t nbytesOut;
   size_t nbytesIn;
   int eomReason;
   char command [CMD_BUF_SIZE];
   char suffix [8];
   char responseBuffer [RES_BUF_SIZE];

   // Ensure not erroneous
   //
   isOkay = false;
   responseCode = 0;

   // Set the response end of string.
   //
   status = pasynOctetSyncIO->setInputEos (this->pIPPortAsynUser, "\r", 1);

   if (status != asynSuccess) {
      errlogPrintf ("%s: can't set serial port %s eos, status=%d\n",
                    __FUNCTION__, this->portName, status);
      return status;
   }

   // Form the full command sent to the device.
   //
   // E.g.:  "0B 01"  => "~ 05 0B 01 B8\r"
   //
   // where the "05" is the address, "0B 01" is the user command,
   // "B8" is the check sum and '\r' is the terminator.
   //
   snprintf (command, sizeof (command), "~ %02X %s ", this->hostAddress, userCommand);

   // Note: the check sum excludes the initial '~' character.
   //
   checkSum = this->calculateCheckSum (command + 1);
   snprintf (suffix, sizeof (suffix), "%02X\r", checkSum);


   // Append the check sum to the command
   //
   strncat (command, suffix, 8);  // use actual size to make annoying warning go away

   pasynOctetSyncIO->flush (this->pIPPortAsynUser);
   status = pasynOctetSyncIO->writeRead
            (this->pIPPortAsynUser, command, strlen (command),
             responseBuffer, sizeof (responseBuffer) - 1, timeout,
             &nbytesOut, &nbytesIn, &eomReason);

   if (status != asynSuccess) return status;

   // Ensure the response is zero terminated.
   //
   if (nbytesIn >= sizeof (responseBuffer)) {
      nbytesIn = sizeof (responseBuffer) - 1;
   }
   responseBuffer [nbytesIn] = '\0';

   char* response = &responseBuffer [0];
   int len = strlen (response);

   // Now left with something like:
   //  "05 OK 00 1.7E-08 MBAR 91",
   //  "05 OK 00 1.4E-04 AMPS 99"
   //  "05 OK 00 6982 B8" or
   //  "05 ER 03 BAD CHECKSUM 19"
   //
   // i.e. status (OK or ER), response code (typicall 00) and response data.
   //
   // Isolate the check sum: last two characters.
   //
   int n = sscanf (response + len - 2, "%x", &checkSum);

   if ((n != 1) || !checkSumIsOk(response, checkSum)) {
      // Bad check sum
      printf ("bad check sum: %s\n", response);
      return asynError;
   }

   // Strip off check sum, and skip the address.
   //
   responseBuffer [len - 3] = '\0';
   response += 3;

   // Now left with something like "OK 00 1.23E-7 TORR"
   // i.e. status (OK or ER), response code (typicall 00) and reponse data.
   // Use common handling method from here.
   //
   status = processResponse (response, reponseHasData, responseSize,
                             userResponse, isOkay, responseCode);

   return status;
}

//------------------------------------------------------------------------------
//
asynStatus DriverGammaQPC::readFromDevice (const char* command,
                                           const bool reponseHasData,
                                           const size_t responseLength,
                                           char* response,   // always zero terminated
                                           bool& isOkay,
                                           int& responseCode)
{
   asynStatus  result;

   switch (this->hostMode) {
      case hmNetwork:
         result = this->readFromNetworkDevice (command, reponseHasData,
                                               responseLength, response,
                                               isOkay, responseCode);
         break;

      case hmSerial:
         result = this->readFromSerialDevice (command, reponseHasData,
                                              responseLength, response,
                                              isOkay, responseCode);
         break;

      default:
         result = asynError;
         break;
   }

   return result;
}


//------------------------------------------------------------------------------
//
DriverGammaQPC::Qualifiers DriverGammaQPC::getQualifier (const asynUser* pasynUser) const
{
   // As we inherit directly from asynPortDriver indexList [0] is zero.
   //
   return (Qualifiers) (pasynUser->reason - this->indexList[0]);
}

//------------------------------------------------------------------------------
//
void DriverGammaQPC::threadFunction()
{
   // Allow IOC to complete initialisation before we start in ernest.
   //
   while (!iocInitComplete && !this->shutdownRequested) {
      epicsThreadSleep (0.05);
   }

   if (this->shutdownRequested) {
      printf("DriverGammaQPC thread %s shutdown\n", this->portName);
      return;  // Stop before we even start if needs be.
   }

   printf("DriverGammaQPC thread %s starting\n", this->portName);

   // Loop forever or until IOC shut down.
   //
   epicsTime timeNow = epicsTime::getCurrent ();
   epicsTime lastTime = timeNow;  // Wait another second before we start.
   unsigned cycle = 0;
   while (!this->shutdownRequested) {

      // If only one or two channels are in use, the cycle interval could be
      // really small. Throttle so that we go no faster than approx. once
      // per second.
      //
      double age = 0.0;
      do {
         epicsThreadSleep (0.02);   // we always do at least one sleep
         if (this->shutdownRequested) break;
         timeNow = epicsTime::getCurrent ();
         age = timeNow - lastTime;
      } while (age < 1.0);
      if (this->shutdownRequested) break;

      lastTime = timeNow;
      cycle = (cycle + 1 ) % 3600;  // eill cycle approx hourly

      if (cycle == 1) {
         this->readModel ();
      }

      if (cycle == 2) {
         this->readFwVersion ();
      }

      for (int channel = 1; channel <= NumberChannels; channel++) {

         // Sometimes the request-response appears to get out of sync,
         // i.e. we get sent the response for the previous request.
         // If the read functions think a retry is worth a go, then we do.
         // We only retry once.
         //
         // Macro function to suspend I/O for 2 seconds or until IOC shutdown requested.
         //
         #define SUSPEND_IO {                             \
            this->deviceData [0].suspend++;               \
            for (int s = 0; s < 10; s++) {                \
               epicsThreadSleep (0.2);                    \
               if (this->shutdownRequested) break;        \
            }                                             \
            if (this->shutdownRequested) break;           \
         }


         DeviceData* devData = &this->deviceData [channel];
         ResponseStatus retry;

         if (!devData->channelInUse) continue;

         if (devData->doPumpOn) {
            this->setPumpOnOff (PumpOn, channel);
            devData->doPumpOn = false;
         }

         if (devData->doPumpOff) {
            this->setPumpOnOff (PumpOff, channel);
            devData->doPumpOff = false;
         }

         if (devData->doSetAutoRestartOn) {
            this->setAutoRestartOnOff (channel, true);
            devData->doSetAutoRestartOn = false;
            devData->doGetAutoRestartStatus = true;
         }

         if (devData->doSetAutoRestartOff) {
            this->setAutoRestartOnOff (channel, false);
            devData->doSetAutoRestartOff = false;
            devData->doGetAutoRestartStatus = true;
         }

         if (devData->doGetAutoRestartStatus) {
            retry = this->readAutoRestart (channel);
            if (retry == rsTryAgain) {
               SUSPEND_IO;
               retry = this->readFloatValue (Current, channel);
            }
            devData->doGetAutoRestartStatus = false;
         }

         retry = this->readStatus (channel);
         if (retry == rsTryAgain) {
            SUSPEND_IO;
            this->readStatus (channel);
         }

         retry = this->readFloatValue (Pressure, channel);
         if (retry == rsTryAgain) {
            SUSPEND_IO;
            this->readFloatValue (Pressure, channel);
         }

         if (cycle % 2 == 0) {
            retry = this->readFloatValue (Voltage, channel);
            if (retry == rsTryAgain) {
               SUSPEND_IO;
               retry = this->readFloatValue (Voltage, channel);
            }

         } else {
            retry = this->readFloatValue (Current, channel);
            if (retry == rsTryAgain) {
               SUSPEND_IO;
               retry = this->readFloatValue (Current, channel);
            }
         }

         this->callParamCallbacks (channel);
         if (this->shutdownRequested) break;

         #undef SUSPEND_IO
      }

      this->deviceData [0].ioStatus [Suspend] = asynSuccess;
      this->setIntegerParam (0, Suspend, this->deviceData [0].suspend);
      this->setParamStatus (0, Suspend, asynSuccess);

      this->deviceData [0].counter = cycle % 100;
      this->deviceData [0].ioStatus [Counter] = asynSuccess;
      this->setIntegerParam (0, Counter, this->deviceData [0].counter);
      this->setParamStatus (0, Counter, asynSuccess);

      this->callParamCallbacks (0);
   }

   printf("DriverGammaQPC thread %s complete\n", this->portName);
}


//------------------------------------------------------------------------------
//
void DriverGammaQPC::logError (const Qualifiers qualifier, const int addr,
                               const char* command, const char* response)
{
   epicsTime timeNow = epicsTime::getCurrent ();
   char date_time [40];
   timeNow.strftime (date_time, sizeof (date_time), "%Y-%m-%d %H:%M:%S.%03f");

   printf ("%s %s[%d]: Unexpected response for %s\n",
           date_time, this->portName, addr,  this->qualifierImage (qualifier));
   printf ("    command:  '%s'\n", command);
   printf ("    response: '%s'\n", response);
}

//------------------------------------------------------------------------------
//
void DriverGammaQPC::readModel ()
{   
   const Qualifiers qualifier = Model;
   const QualifierDefinitions* pqd = &qualifierList [qualifier];

   DeviceData* devData = &this->deviceData [0];

   char responseBuffer [sizeof (devData->model)];
   bool okay;
   int responseCode;
   asynStatus status;

   status = this->readFromDevice (pqd->command, true, sizeof (responseBuffer),
                                  responseBuffer, okay, responseCode);

   if (!okay) {
      status = asynError;
   }

   if (status == asynSuccess) {
      snprintf (devData->model, sizeof (devData->model), "%s", responseBuffer);
      this->setStringParam (0, qualifier, devData->model);
   }

   devData->ioStatus [qualifier] = status;
   this->setParamStatus (0, qualifier, status);
}

//------------------------------------------------------------------------------
//
void DriverGammaQPC::readFwVersion ()
{
   static const char* prefix = "FIRMWARE VERSION: ";
   static const int prefixlen = strlen (prefix);

   const Qualifiers qualifier = FWVersion;
   const QualifierDefinitions* pqd = &qualifierList [qualifier];

   DeviceData* devData = &this->deviceData [0];

   char responseBuffer [RES_BUF_SIZE];
   bool okay;
   int responseCode;
   asynStatus status;

   status = this->readFromDevice (pqd->command, true, sizeof (responseBuffer),
                                  responseBuffer, okay, responseCode);

   if (!okay) {
      status = asynError;
   }

   if (status == asynSuccess) {
      // search for FIRMWARE VERSION: and remove it
      //
      char* search = strstr (responseBuffer, prefix);
      if (search != NULL) {
         snprintf (devData->fwVersion, sizeof (devData->fwVersion), "%s", search + prefixlen);
         this->setStringParam (0, qualifier, devData->fwVersion);
      } else {
         status = asynError;
      }
   }

   devData->ioStatus [qualifier] = status;
   this->setParamStatus (0, qualifier, status);
}


//------------------------------------------------------------------------------
//
void DriverGammaQPC::setPumpOnOff (const Qualifiers qualifier, const int addr)
{
   const QualifierDefinitions* pqd = &qualifierList [qualifier];

   DeviceData* devData = &this->deviceData [addr];

   char command [CMD_BUF_SIZE];
   char responseBuffer [RES_BUF_SIZE];
   bool okay;
   int responseCode;
   asynStatus status;

   // Add channel address to the basic command.
   //
   snprintf (command, sizeof (command), pqd->command, addr);

   // Send command request to device, read the response.
   //
   status = this->readFromDevice (command, true, sizeof (responseBuffer),
                                  responseBuffer, okay, responseCode);

   devData->ioStatus [qualifier] = status;
}

//------------------------------------------------------------------------------
//
void DriverGammaQPC::setAutoRestartOnOff (const int addr, const bool toOn)
{
   const Qualifiers qualifier = SetAutoRestart;
   const QualifierDefinitions* pqd = &qualifierList [qualifier];
   const char x = toOn ? 'Y' : 'N';

   DeviceData* devData = &this->deviceData [addr];

   char command [CMD_BUF_SIZE];
   char responseBuffer [RES_BUF_SIZE];
   bool okay;
   int responseCode;
   asynStatus status;

   // Add channel address and on/off to the basic command.
   //
   snprintf (command, sizeof (command), pqd->command, addr, x);

   // Send command request to device, read the response.
   //
   status = this->readFromDevice (command, true, sizeof (responseBuffer),
                                  responseBuffer, okay, responseCode);

   devData->ioStatus [qualifier] = status;
}

//------------------------------------------------------------------------------
//
DriverGammaQPC::ResponseStatus
DriverGammaQPC::readStatus (const int addr)
{
   const Qualifiers qualifier = Status;
   const QualifierDefinitions* pqd = &qualifierList [qualifier];

   DeviceData* devData = &this->deviceData [addr];

   ResponseStatus result = rsFail;
   char command [CMD_BUF_SIZE];
   char responseBuffer [RES_BUF_SIZE];
   bool okay;
   int responseCode;
   asynStatus status;
   epicsUInt32 value = UNKNOWN_STATUS;

   // Add channel address to the basic command.
   //
   snprintf (command, sizeof (command), pqd->command, addr);

   // Send command request to device, read the response.
   //
   status = this->readFromDevice (command, true, sizeof (responseBuffer),
                                  responseBuffer, okay, responseCode);

   if (!okay) {
      status = asynError;
   }

   if (status == asynSuccess) {
      char readValue [RES_BUF_SIZE];
      int codeValue;

      // Empty readValue before calling sscanf - no trailing 0 appended.
      //
      for (int j = 0; j < ARRAY_LENGTH (readValue); j++) readValue [j] = 0;
      int n = sscanf (responseBuffer, pqd->pattern, &readValue, &codeValue);

      // We are expecting 1 or 2 values - the trailing 00 is not present on all status responses
      //
      if (n >= 1) {
         // We have a status string - to a look up to see if it is one we know about.
         //
         n = DriverGammaQPC::indexOfItem (readValue, channelStatusList);
         if (n >= 0) {
            value = n;
            result = rsOkay;
         } else {
            this->logError (qualifier, addr, command, responseBuffer);
            status = asynError;
            result = rsTryAgain;
         }
      } else {
         this->logError (qualifier, addr, command, responseBuffer);
         status = asynError;
         result = rsTryAgain;
      }
   }

   devData->status = value;
   this->setUIntDigitalParam (addr, qualifier, devData->status, 0x0F);

   devData->ioStatus [qualifier] = status;
   this->setParamStatus (addr, qualifier, status);

   return result;
}

//------------------------------------------------------------------------------
//
DriverGammaQPC::ResponseStatus
DriverGammaQPC::readAutoRestart (const int addr)
{
   const Qualifiers qualifier = GetAutoRestart;
   const QualifierDefinitions* pqd = &qualifierList [qualifier];

   DeviceData* devData = &this->deviceData [addr];

   ResponseStatus result = rsFail;
   char command [CMD_BUF_SIZE];
   char responseBuffer [RES_BUF_SIZE];
   bool okay;
   int responseCode;
   asynStatus status;
   epicsUInt32 value = UNKNOWN_STATUS;

   // Add channel address to the basic command.
   //
   snprintf (command, sizeof (command), pqd->command, addr);

   // Send command request to device, read the response.
   //
   status = this->readFromDevice (command, true, sizeof (responseBuffer),
                                  responseBuffer, okay, responseCode);

   if (!okay) {
      status = asynError;
   }

   if (status == asynSuccess) {
      char readValue [RES_BUF_SIZE];

      // Empty readValue before calling sscanf - no trailing 0 appended.
      //
      for (int j = 0; j < ARRAY_LENGTH (readValue); j++) readValue [j] = 0;
      int n = sscanf (responseBuffer, pqd->pattern, &readValue);

      // We are expecting 1 string value: "YES" or "NO"
      //
      if (n == 1) {
         // We have a status string - to a look up to see if it is one we know about.
         //
         n = DriverGammaQPC::indexOfItem (readValue, autoRestartStatusList);
         if (n >= 0) {
            value = n;
            result = rsOkay;
         } else {
            this->logError (qualifier, addr, command, responseBuffer);
            status = asynError;
            result = rsTryAgain;
         }
      } else {
         this->logError (qualifier, addr, command, responseBuffer);
         status = asynError;
         result = rsTryAgain;
      }
   }

   devData->autoRestartStatus = value;
   this->setUIntDigitalParam (addr, qualifier, devData->status, 0x0F);

   devData->ioStatus [qualifier] = status;
   this->setParamStatus (addr, qualifier, status);

   return result;
}

//------------------------------------------------------------------------------
//
DriverGammaQPC::ResponseStatus
DriverGammaQPC::readFloatValue (const Qualifiers qualifier, const int addr)
{
   const QualifierDefinitions* pqd = &qualifierList [qualifier];
   DeviceData* devData = &this->deviceData [addr];

   ResponseStatus result = rsFail;
   char command [CMD_BUF_SIZE];
   char responseBuffer [RES_BUF_SIZE];
   bool okay;
   int responseCode;
   asynStatus status;

   // Add channel address to the basic command.
   //
   snprintf (command, sizeof (command), pqd->command, addr);

   // Send command request to device, read the response.
   //
   status = this->readFromDevice (command, true, sizeof (responseBuffer),
                                  responseBuffer, okay, responseCode);
   if (!okay) {
      status = asynError;
   }

   if (status == asynSuccess) {
      // We use sscanf to read the value. However sscanf does not check for
      // the tailing MBAR (for pressure) or AMPS (for current). However if
      // we append and scan for another item, this will ensure sscanf does
      // what we want.
      //
      static const int hardyRamanujan = 1729;  // in practice any number would do

      // Form the modified response with " 1729" appended.
      //
      char modifiedResponse [RES_BUF_SIZE + 6];  // +6 makes warning go away
      snprintf (modifiedResponse, sizeof (modifiedResponse), "%s %d",
                responseBuffer, hardyRamanujan);

      double readValue = 0.0;
      int checkValue = -1;

      int n = sscanf (modifiedResponse, pqd->pattern, &readValue, &checkValue);

      // We are expecting two and only two values.
      //
      if ((n == 2) && (checkValue == hardyRamanujan)) {
         // Save and convert values to more suitable display friendly units.
         //
         if (qualifier == Pressure) {            
            // NOTE: setDoubleParam applies a same-value check - which we do not
            // want - that's what ADEL/MDEL is for and we want the record to process
            // even if the value is the same. Tickle the value to mitigate this
            // apsect of the port driver. We only worry about this for the pressure.
            //
            if (devData->pressure == readValue) {
               readValue = readValue * 1.000000000001;
            }
            devData->pressure = readValue;

         } else if (qualifier == Current) {
            readValue = readValue * 1.0e+6;  // Amps to uA
            devData->current = readValue;

         } else if (qualifier == Voltage) {
            readValue = readValue * 1.0e-3;  // Volts to kV
            devData->voltage = readValue;
         }

         this->setDoubleParam (addr, qualifier, readValue);
         result = rsOkay;

      } else {
         this->logError (qualifier, addr, command, responseBuffer);
         status = asynError;
         result = rsTryAgain;
      }
   }

   devData->ioStatus [qualifier] = status;
   this->setParamStatus (addr, qualifier, status);

   return result;
}

//------------------------------------------------------------------------------
//
void DriverGammaQPC::shutdown()
{
   this->shutdownRequested = true;
}

//------------------------------------------------------------------------------
// static
const char* DriverGammaQPC::qualifierImage (const Qualifiers q)
{
   static char result[40];

   if ((q >= 0) && (q < ARRAY_LENGTH (qualifierList))) {
      return qualifierList[q].name;
   } else {
      sprintf (result, "unknown (%d)", q);
      return result;
   }
}

//------------------------------------------------------------------------------
// static
void DriverGammaQPC::classThreadFunction (void* parm)
{
   if (parm) {
      // epicsThreadMustCreate expects a regular function, not a class instance function.
      // Convert and verify the argument is a DriverGammaQPC object, then call class
      // instance function.
      //
      DriverGammaQPC* self = reinterpret_cast<DriverGammaQPC*>(parm);
      if (self && (self->objectCheck == OBJECT_CHECK)) {
         self->threadFunction();  // call actual thread function method.
      } else {
         printf ("threadFunction - object check fail");
      }
   } else {
      printf ("threadFunction - null parameter");
   }
}

//------------------------------------------------------------------------------
// static
void DriverGammaQPC::classHookCallback (initHookState state)
{
   // Only a state - there is no parameter referencing this.
   //
   if (state == initHookAfterIocRunning) {
      iocInitComplete = true;
   }
}

//------------------------------------------------------------------------------
// static
void DriverGammaQPC::classShutdown (void* arg)
{
   if (arg) {
      // epicsAtExit expects a regular function, not a class instance function.
      // Convert and verify the argument is a DriverGammaQPC object, then call
      // class instance function.
      //
      DriverGammaQPC* self = reinterpret_cast<DriverGammaQPC*>(arg);
      if (self && (self->objectCheck == OBJECT_CHECK)) {
         self->shutdown();  // call actual shutdown method.
      } else {
         printf("shutdown - object check fail");
      }
   } else {
      printf("shutdown - null parameter");
   }
}


//------------------------------------------------------------------------------
// static
bool DriverGammaQPC::addressIsValid (const Qualifiers qualfier, const int addr)
{
   bool result;

   switch (qualfier) {
      case Version:
      case Model:
      case FWVersion:
      case Counter:
         result = (addr == 0);
         break;

      case Status:
      case Pressure:
      case Current:
      case Voltage:
      case PumpOn:
      case PumpOff:
      case SetAutoRestart:
      case GetAutoRestart:
          result = (addr >= 1) && (addr <= NumberChannels);
         break;

      default:
         result = false;
         break;
   }

   return result;
}


//------------------------------------------------------------------------------
// static
//
int DriverGammaQPC::calculateCheckSum (const char* data)
{
   const int len = strnlen (data, RES_BUF_SIZE);

   int sum = 0;

   for (int j = 0; j < len; j++) {
      sum += data[j];
   }

   // Bitwise And with 255 is the same as finding the remainder
   // when dividing by 256.
   //
   return sum & 255;
}

//------------------------------------------------------------------------------
// static - cribbed from GammaMPC
// Note: the checkSumIsOk function ingnores the last two characters of
// data which holds the returned check sum.
//
bool DriverGammaQPC::checkSumIsOk (const char* data, const int checksum)
{
   const int len = strnlen (data, RES_BUF_SIZE) - 2;

   int sum = 0;
   for (int i = 0; i < len; i++) {
      sum += data[i];
   }

   // Bitwise And with 255 is the same as finding the remainder
   // when dividing by 256.
   //
   int rem = (sum & 255);

   return (rem == checksum);
}

//------------------------------------------------------------------------------
//
int DriverGammaQPC::indexOfItem (const char* item, const char* list[])
{
   int result = -1;

   for (int j = 0; list [j] != NULL; j++) {
      if (strcmp (item, list [j]) == 0) {
         // found it
         result = j;
         break;
      }
   }
   return result;
}

//==============================================================================
// IOC shell commands
//==============================================================================
//
static const iocshArg port_name_arg =        { "ASYN port name", iocshArgString };
static const iocshArg host_information_arg = { "Gamma QPC host", iocshArgString };
static const iocshArg host_mode_arg =        { "Host mode (0 - network, 1 - serial)", iocshArgInt };
static const iocshArg host_address_arg =     { "Host address for serial mode (usually set to 5)", iocshArgInt };

static const iocshArg *const GammaQPC_Configure_Args[] = {
   &port_name_arg,
   &host_information_arg,
   &host_mode_arg,
   &host_address_arg
};

static const iocshFuncDef GammaQPC_Configure_Func_Def = {
   "GammaQPCConfigure", 4, GammaQPC_Configure_Args,
   "Configure an ASYN port driver for a GammaQPCion pump controller.\n"
   "ASYN port name:  as used in the INP/OUT fields in the associated database files.\n"
   "Gamma QPC host:  name/ip addr and port  (latter is 23 for network connection).\n"
   "Host mode: mode: 0 - network (direct), 1 - serial via a MOXA.\n"
   "Host address:    only applies to serial mode. By convension this is set to 5.\n"
   "\n"
};

//------------------------------------------------------------------------------
//
static void Call_GammaQPC_Configure (const iocshArgBuf* args)
{
   // Do a basic validation.
   //
   if ((args[0].sval == NULL) || (strlen (args[0].sval) == 0)) {
      errlogPrintf ("GammaQPC: Null/empty ASYN port name\n");
      return;
   }

   if ((args[1].sval == NULL) || (strlen (args[1].sval) == 0)) {
      errlogPrintf ("GammaQPC: port %s: Null/empty host information\n", args[0].sval);
      return;
   }

   const int m = args[2].ival;
   if ((m != 0) && (m != 1)) {
      errlogPrintf ("GammaQPC: port %s: invalid host mode %d\n", args[0].sval, m);
      return;
   }

   // If serial mode, validate the address.
   //
   if (m == 1) {
      const int a =  args[3].ival;
      if ((a < 0) || (a > 255)) {
         errlogPrintf ("GammaQPC: port %s: invalid host address %d, (try 5 if unsure)\n",
                       args[0].sval, a);
         return;
      }
   }

   new DriverGammaQPC (args[0].sval, args[1].sval, args[2].ival, args[3].ival);
}

//------------------------------------------------------------------------------
//
static void GammaQPCStartup (void)
{
   printf ("DriverGammaQPC Startup version %s\n", driver_version);
   iocshRegister (&GammaQPC_Configure_Func_Def, Call_GammaQPC_Configure);
}

epicsExportRegistrar (GammaQPCStartup);

// end
