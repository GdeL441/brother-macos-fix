/*
 * brother_usb_bench.c
 *
 * Native arm64 IOKit USB unidirectional diagnostic & benchmark utility for
 * Brother MFC-295CN (Vendor ID 0x04f9, Printer Class 0x07, SubClass 0x01).
 *
 * Usage:
 *   brother-usb-bench --list
 *   brother-usb-bench --send <file.prn>
 */

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOCFPlugIn.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/usb/IOUSBLib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define BROTHER_VENDOR_ID 0x04f9
#define USB_CLASS_PRINTER 0x07
#define USB_SUBCLASS_PRINTER 0x01
#define WRITE_CHUNK_SIZE (64 * 1024)
#define WRITE_TIMEOUT_MS 15000

static double monotonic_seconds(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0.0;
    }
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static IOUSBInterfaceInterface300 **open_interface(io_service_t service) {
    IOCFPlugInInterface **plugIn = NULL;
    SInt32 score = 0;
    kern_return_t kr = IOCreatePlugInInterfaceForService(
        service, kIOUSBInterfaceUserClientTypeID, kIOCFPlugInInterfaceID, &plugIn, &score);
    if (kr != kIOReturnSuccess || !plugIn) {
        return NULL;
    }

    IOUSBInterfaceInterface300 **intf = NULL;
    HRESULT hr = (*plugIn)->QueryInterface(
        plugIn, CFUUIDGetUUIDBytes(kIOUSBInterfaceInterfaceID300), (LPVOID *)&intf);
    (*plugIn)->Release(plugIn);

    if (hr != S_OK || !intf) {
        return NULL;
    }
    return intf;
}

static uint8_t find_bulk_out_pipe(IOUSBInterfaceInterface300 **intf) {
    UInt8 numEndpoints = 0;
    if ((*intf)->GetNumEndpoints(intf, &numEndpoints) != kIOReturnSuccess) {
        return 0;
    }

    for (UInt8 pipeRef = 1; pipeRef <= numEndpoints; pipeRef++) {
        UInt8 direction = 0, number = 0, transferType = 0, interval = 0;
        UInt16 maxPacketSize = 0;
        IOReturn kr = (*intf)->GetPipeProperties(
            intf, pipeRef, &direction, &number, &transferType, &maxPacketSize, &interval);
        if (kr == kIOReturnSuccess && direction == kUSBOut && transferType == kUSBBulk) {
            return pipeRef;
        }
    }
    return 0;
}

static int run_usb(int do_send, const char *send_path) {
    CFMutableDictionaryRef matching = IOServiceMatching(kIOUSBInterfaceClassName);
    if (!matching) {
        fprintf(stderr, "ERROR: IOServiceMatching failed\n");
        return 1;
    }

    io_iterator_t iter = 0;
    kern_return_t kr = IOServiceGetMatchingServices(kIOMainPortDefault, matching, &iter);
    if (kr != kIOReturnSuccess) {
        fprintf(stderr, "ERROR: IOServiceGetMatchingServices failed (0x%x)\n", kr);
        return 1;
    }

    uint8_t *file_buf = NULL;
    size_t file_len = 0;
    if (do_send) {
        FILE *fp = fopen(send_path, "rb");
        if (!fp) {
            perror("fopen");
            IOObjectRelease(iter);
            return 1;
        }
        fseek(fp, 0, SEEK_END);
        long sz = ftell(fp);
        fseek(fp, 0, SEEK_SET);
        if (sz <= 0) {
            fprintf(stderr, "ERROR: empty or invalid file: %s\n", send_path);
            fclose(fp);
            IOObjectRelease(iter);
            return 1;
        }
        file_len = (size_t)sz;
        file_buf = malloc(file_len);
        if (!file_buf || fread(file_buf, 1, file_len, fp) != file_len) {
            fprintf(stderr, "ERROR: failed to read %s\n", send_path);
            free(file_buf);
            fclose(fp);
            IOObjectRelease(iter);
            return 1;
        }
        fclose(fp);
    }

    int found = 0;
    int sent = 0;
    io_service_t service;
    while ((service = IOIteratorNext(iter)) != 0) {
        IOUSBInterfaceInterface300 **intf = open_interface(service);
        IOObjectRelease(service);
        if (!intf) {
            continue;
        }

        UInt16 vendor = 0, product = 0;
        UInt8 cls = 0, subcls = 0, proto = 0;
        (*intf)->GetDeviceVendor(intf, &vendor);
        (*intf)->GetDeviceProduct(intf, &product);
        (*intf)->GetInterfaceClass(intf, &cls);
        (*intf)->GetInterfaceSubClass(intf, &subcls);
        (*intf)->GetInterfaceProtocol(intf, &proto);

        if (vendor == BROTHER_VENDOR_ID && cls == USB_CLASS_PRINTER &&
            subcls == USB_SUBCLASS_PRINTER) {
            found++;
            printf("Found Brother USB Printer Interface #%d: VID=0x%04x PID=0x%04x "
                   "Class=0x%02x SubClass=0x%02x Proto=0x%02x\n",
                   found, vendor, product, cls, subcls, proto);

            if (do_send && !sent) {
                IOReturn ok = (*intf)->USBInterfaceOpen(intf);
                if (ok != kIOReturnSuccess) {
                    fprintf(stderr,
                            "ERROR: USBInterfaceOpen failed (0x%x) — is CUPS currently holding the device?\n",
                            ok);
                    (*intf)->Release(intf);
                    free(file_buf);
                    IOObjectRelease(iter);
                    return 1;
                }

                uint8_t bulk_out = find_bulk_out_pipe(intf);
                if (bulk_out == 0) {
                    fprintf(stderr, "ERROR: no Bulk OUT pipe found\n");
                    (*intf)->USBInterfaceClose(intf);
                    (*intf)->Release(intf);
                    free(file_buf);
                    IOObjectRelease(iter);
                    return 1;
                }

                printf("Sending %zu bytes unidirectionally over Bulk OUT pipe %u...\n",
                       file_len, bulk_out);
                double t0 = monotonic_seconds();
                size_t off = 0;
                while (off < file_len) {
                    UInt32 chunk = (UInt32)((file_len - off) > WRITE_CHUNK_SIZE
                                                ? WRITE_CHUNK_SIZE
                                                : (file_len - off));
                    IOReturn wr = (*intf)->WritePipeTO(
                        intf, bulk_out, file_buf + off, chunk, WRITE_TIMEOUT_MS, WRITE_TIMEOUT_MS);
                    if (wr == kIOUSBPipeStalled) {
                        (*intf)->ClearPipeStallBothEnds(intf, bulk_out);
                        wr = (*intf)->WritePipeTO(
                            intf, bulk_out, file_buf + off, chunk, WRITE_TIMEOUT_MS, WRITE_TIMEOUT_MS);
                    }
                    if (wr != kIOReturnSuccess) {
                        fprintf(stderr, "ERROR: WritePipeTO failed at offset %zu (0x%x)\n", off, wr);
                        (*intf)->USBInterfaceClose(intf);
                        (*intf)->Release(intf);
                        free(file_buf);
                        IOObjectRelease(iter);
                        return 1;
                    }
                    off += chunk;
                }
                double dt = monotonic_seconds() - t0;
                printf("Sent %zu bytes in %.3fs (%.1f KB/s)\n",
                       file_len, dt, dt > 0.0 ? (file_len / 1024.0) / dt : 0.0);
                (*intf)->USBInterfaceClose(intf);
                sent = 1;
            }
        }
        (*intf)->Release(intf);
    }

    free(file_buf);
    IOObjectRelease(iter);

    if (found == 0) {
        printf("No Brother USB Printer interfaces (VID=0x04f9, Class=0x07, SubClass=0x01) found.\n");
    }
    return 0;
}

static void usage(const char *prog) {
    fprintf(stderr, "Usage:\n  %s --list\n  %s --send <file.prn>\n", prog, prog);
}

int main(int argc, char *argv[]) {
    if (argc == 2 && strcmp(argv[1], "--list") == 0) {
        return run_usb(0, NULL);
    }
    if (argc == 3 && strcmp(argv[1], "--send") == 0) {
        return run_usb(1, argv[2]);
    }
    usage(argv[0]);
    return 2;
}
