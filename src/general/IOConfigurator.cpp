#include "IOConfigurator.h"

#ifdef __HIDAPI__
#include <hidapi/hidapi.h>
#include "../cab/out/ps/Pinscape.h"
#include "../cab/out/pspico/PinscapePico.h"
#include "../cab/out/lw/LedWiz.h"
#include "../cab/out/dudescab/DudesCab.h"
#include "../cab/out/adressableledstrip/UMXControllerAutoConfigurator.h"
#ifdef __APPLE__
#include <hidapi/hidapi_darwin.h>
#endif
#endif
#ifdef __LIBUSB__
#include "../cab/out/pac/PacDriveSingleton.h"
#endif

#include <string>

namespace DOF
{

void IOConfigurator::Initialize()
{
#ifdef __HIDAPI__
   hid_init();
#ifdef __APPLE__
   hid_darwin_set_open_exclusive(0);
#endif
#endif
}

void IOConfigurator::Shutdown()
{
#ifdef __LIBUSB__
   PacDriveSingleton::GetInstance().Shutdown();
#endif
#ifdef __HIDAPI__
   Pinscape::ClearDevices();
   PinscapePico::ClearDevices();
   LedWiz::ClearDevices();
   DudesCab::ClearDevices();
   UMXControllerAutoConfigurator::ClearDevices();
   hid_exit();
#endif
}

}
