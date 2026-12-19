// SPDX-License-Identifier: MIT
// Identifiers of the Westwood Online interfaces and classes, taken from their uuid attributes.
#include <windows.h>
#include <objbase.h>

#include "wolapi/wolapi.h"

#define RA2_UUID_OF(name, type) EXTERN_C const GUID name = __uuidof(type)

RA2_UUID_OF(IID_IRTPatcher, IRTPatcher);
RA2_UUID_OF(IID_IRTPatcherEvent, IRTPatcherEvent);
RA2_UUID_OF(IID_IChat, IChat);
RA2_UUID_OF(IID_IChatEvent, IChatEvent);
RA2_UUID_OF(IID_IDownload, IDownload);
RA2_UUID_OF(IID_IDownloadEvent, IDownloadEvent);
RA2_UUID_OF(IID_INetUtil, INetUtil);
RA2_UUID_OF(IID_INetUtilEvent, INetUtilEvent);
RA2_UUID_OF(IID_IChat2, IChat2);
RA2_UUID_OF(IID_IChat2Event, IChat2Event);
RA2_UUID_OF(IID_IIGROptions, IIGROptions);
RA2_UUID_OF(CLSID_RTPatcher, RTPatcher);
RA2_UUID_OF(CLSID_Chat, Chat);
RA2_UUID_OF(CLSID_Download, Download);
RA2_UUID_OF(CLSID_IGROptions, IGROptions);
RA2_UUID_OF(CLSID_NetUtil, NetUtil);
RA2_UUID_OF(CLSID_Chat2, Chat2);
EXTERN_C const GUID LIBID_WOLAPILib = {0x925CDED1, 0x71B9, 0x11D1, {0xB1, 0xC5, 0x00, 0x60, 0x97, 0x17, 0x65, 0x56}};
