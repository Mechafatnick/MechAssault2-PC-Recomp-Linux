/* <winioctl.h> on Linux: the storage query the first-run hardware check makes. A volume is not opened by drive letter
 * here (CreateFile of "\\.\X:" fails), so the query is never sent and the disk type stays unknown. */
#ifndef MA2_LINUX_WINIOCTL_H
#define MA2_LINUX_WINIOCTL_H
#include <windows.h>
typedef enum _STORAGE_PROPERTY_ID { StorageDeviceProperty = 0, StorageDeviceSeekPenaltyProperty = 7,
                                    StorageDeviceTrimProperty = 8 } STORAGE_PROPERTY_ID;
typedef enum _STORAGE_QUERY_TYPE { PropertyStandardQuery = 0, PropertyExistsQuery = 1 } STORAGE_QUERY_TYPE;
typedef struct _STORAGE_PROPERTY_QUERY {
    STORAGE_PROPERTY_ID PropertyId; STORAGE_QUERY_TYPE QueryType; BYTE AdditionalParameters[1];
} STORAGE_PROPERTY_QUERY, *PSTORAGE_PROPERTY_QUERY;
typedef struct _DEVICE_SEEK_PENALTY_DESCRIPTOR { DWORD Version, Size; BOOLEAN IncursSeekPenalty; } DEVICE_SEEK_PENALTY_DESCRIPTOR;
#define IOCTL_STORAGE_QUERY_PROPERTY 0x002D1400u
#define FSCTL_SET_SPARSE             0x000900C4u
static inline BOOL DeviceIoControl(HANDLE h, DWORD code, LPVOID in, DWORD in_size, LPVOID out, DWORD out_size,
                                   LPDWORD returned, LPVOID overlapped)
{
    (void)h; (void)code; (void)in; (void)in_size; (void)out; (void)out_size; (void)overlapped;
    if (returned) *returned = 0;
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}
#endif
