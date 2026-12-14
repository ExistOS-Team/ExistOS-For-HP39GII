/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 * $Id$
 *
 * Copyright (C) 2010 Amaury Pouly
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 *
 ****************************************************************************/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <errno.h>
#include <libusb.h>
#include <stdint.h>
#include <stdbool.h>
#include <getopt.h>

bool g_debug = false;

#ifndef MIN
#define MIN(a,b) ((a) < (b) ? (a) : (b))
#endif

#ifndef MAX
#define MAX(a,b) ((a) > (b) ? (a) : (b))
#endif

static void put32be(uint8_t *buf, uint32_t i)
{
    *buf++ = (i >> 24) & 0xff;
    *buf++ = (i >> 16) & 0xff;
    *buf++ = (i >> 8) & 0xff;
    *buf++ = i & 0xff;
}

enum dev_type_t
{
    PROBE_DEVICE,
    HID_DEVICE,
    RECOVERY_DEVICE,
};

struct dev_info_t
{
    uint16_t vendor_id;
    uint16_t product_id;
    unsigned xfer_size;
    enum dev_type_t dev_type;
};

struct dev_info_t g_dev_info[] =
{
    {0x066f, 0x3780, 1024, HID_DEVICE}, /* i.MX233 / STMP3780 */
    {0x066f, 0x3770, 48, HID_DEVICE}, /* STMP3770 */
    {0x15A2, 0x004F, 1024, HID_DEVICE}, /* i.MX28 */
    {0x066f, 0x3600, 4096, RECOVERY_DEVICE}, /* STMP36xx */
};

/* Command Block Descriptor (CDB) */
struct hid_cdb_t
{
    uint8_t command;
    uint32_t length; // big-endian!
    uint8_t reserved[11];
} __attribute__((packed));

// command
#define BLTC_DOWNLOAD_FW    2

/* Command Block Wrapper (CBW) */
struct hid_cbw_t
{
    uint32_t signature; // BLTC or PITC
    uint32_t tag; // returned in CSW
    uint32_t length; // number of bytes to transfer
    uint8_t flags;
    uint8_t reserved[2];
    struct hid_cdb_t cdb;
} __attribute__((packed));

/* HID Command Report */
struct hid_cmd_report_t
{
    uint8_t report_id;
    struct hid_cbw_t cbw;
} __attribute__((packed));

// report id
#define HID_BLTC_DATA_REPORT    2
#define HID_BLTC_CMD_REPORT     1

// signature
#define CBW_BLTC    0x43544C42  /* "BLTC" */
#define CBW_PITC    0x43544950  /* "PITC" */
// flags
#define CBW_DIR_IN  0x80
#define CBW_DIR_OUT 0x00

/* Command Status Wrapper (CSW) */
struct hid_csw_t
{
    uint32_t signature; // BLTS or PITS
    uint32_t tag; // given in CBW
    uint32_t residue; // number of bytes not transferred
    uint8_t status;
} __attribute__((packed));
// signature
#define CSW_BLTS    0x53544C42 /* "BLTS" */
#define CSW_PITS    0x53544950 /* "PITS" */
// status
#define CSW_PASSED      0x00
#define CSW_FAILED      0x01
#define CSW_PHASE_ERROR 0x02

/* HID Status Report */
struct hid_status_report_t
{
    uint8_t report_id;
    struct hid_csw_t csw;
} __attribute__((packed));

#define HID_BLTC_STATUS_REPORT  4

static int send_hid(libusb_device_handle *dev, int xfer_size, uint8_t *data, size_t size, int nr_xfers)
{
    if(xfer_size <= 0 || size > UINT32_MAX || nr_xfers <= 0)
    {
        fprintf(stderr, "Error: invalid HID transfer parameters\n");
        return -1;
    }

    int ret = libusb_detach_kernel_driver(dev, 0);
    if(ret < 0 && ret != LIBUSB_ERROR_NOT_FOUND && ret != LIBUSB_ERROR_NOT_SUPPORTED)
        fprintf(stderr, "Warning: cannot detach kernel driver: %s\n", libusb_error_name(ret));

    ret = libusb_claim_interface(dev, 0);
    if(ret < 0)
    {
        fprintf(stderr, "Error: cannot claim interface: %s\n", libusb_error_name(ret));
        return ret;
    }

    int status = -1;
    int recv_size = 0;
    bool xfer_failed = false;
    uint32_t my_tag = 0xcafebabe;
    uint8_t *xfer_buf = malloc(1 + (size_t)xfer_size);
    if(xfer_buf == NULL)
    {
        fprintf(stderr, "Error: out of memory allocating transfer buffer\n");
        libusb_release_interface(dev, 0);
        return -1;
    }

    struct hid_cmd_report_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.report_id = HID_BLTC_CMD_REPORT;
    cmd.cbw.signature = CBW_BLTC;
    cmd.cbw.tag = my_tag;
    cmd.cbw.length = (uint32_t)size;
    cmd.cbw.flags = CBW_DIR_OUT;
    cmd.cbw.cdb.command = BLTC_DOWNLOAD_FW;
    put32be((void *)&cmd.cbw.cdb.length, (uint32_t)size);

    ret = libusb_control_transfer(dev,
        LIBUSB_REQUEST_TYPE_CLASS | LIBUSB_RECIPIENT_INTERFACE, 0x9, 0x201, 0,
        (void *)&cmd, sizeof(cmd), 1000);
    if(ret < 0)
    {
        fprintf(stderr, "transfer error at init step: %s\n", libusb_error_name(ret));
        xfer_failed = true;
        goto Lstatus;
    }

    for(int i = 0; i < nr_xfers; i++)
    {
        xfer_buf[0] = HID_BLTC_DATA_REPORT;
        memcpy(&xfer_buf[1], &data[(size_t)i * (size_t)xfer_size], (size_t)xfer_size);

        ret = libusb_control_transfer(dev,
            LIBUSB_REQUEST_TYPE_CLASS | LIBUSB_RECIPIENT_INTERFACE,
            0x9, 0x202, 0, xfer_buf, xfer_size + 1, 1000);
        if(ret < 0)
        {
            fprintf(stderr, "transfer error at send step %d: %s\n", i, libusb_error_name(ret));
            xfer_failed = true;
            goto Lstatus;
        }
    }

    Lstatus:
    ret = libusb_interrupt_transfer(dev, 0x81, xfer_buf, xfer_size,
        &recv_size, 1000);
    if(ret == 0 && recv_size == (int)sizeof(struct hid_status_report_t))
    {
        struct hid_status_report_t *report = (void *)xfer_buf;
        if(report->report_id != HID_BLTC_STATUS_REPORT)
        {
            fprintf(stderr, "Error: got non-status report\n");
            status = -1;
            goto Ldone;
        }
        if(report->csw.signature != CSW_BLTS)
        {
            fprintf(stderr, "Error: status report signature mismatch\n");
            status = -2;
            goto Ldone;
        }
        if(report->csw.tag != my_tag)
        {
            fprintf(stderr, "Error: status report tag mismatch\n");
            status = -3;
            goto Ldone;
        }
        if(report->csw.residue != 0)
            printf("Warning: %u bytes were not transferred\n", report->csw.residue);
        switch(report->csw.status)
        {
            case CSW_PASSED:
                if(xfer_failed)
                {
                    fprintf(stderr, "Error: transfer failed despite passed status report\n");
                    status = -5;
                }
                else
                {
                    printf("Status: Passed\n");
                    status = 0;
                }
                break;
            case CSW_FAILED:
                fprintf(stderr, "Status: Failed\n");
                status = -1;
                break;
            case CSW_PHASE_ERROR:
                fprintf(stderr, "Status: Phase Error\n");
                status = -2;
                break;
            default:
                fprintf(stderr, "Status: Unknown Error (0x%02x)\n", report->csw.status);
                status = -3;
                break;
        }
    }
    else if(ret < 0)
    {
        fprintf(stderr, "Error: cannot get status report: %s\n", libusb_error_name(ret));
        status = ret;
    }
    else
    {
        fprintf(stderr, "Error: status report has wrong size (%d)\n", recv_size);
        status = -4;
    }

    Ldone:
    free(xfer_buf);
    libusb_release_interface(dev, 0);
    return status;
}

static int send_recovery(libusb_device_handle *dev, int xfer_size, uint8_t *data, size_t size, int nr_xfers)
{
    (void) nr_xfers;
    if(xfer_size <= 0)
    {
        fprintf(stderr, "Error: invalid recovery transfer size\n");
        return -1;
    }

    // there should be no kernel driver attached but in doubt...
    int ret = libusb_detach_kernel_driver(dev, 0);
    if(ret < 0 && ret != LIBUSB_ERROR_NOT_FOUND && ret != LIBUSB_ERROR_NOT_SUPPORTED)
        fprintf(stderr, "Warning: cannot detach kernel driver: %s\n", libusb_error_name(ret));

    ret = libusb_claim_interface(dev, 0);
    if(ret < 0)
    {
        fprintf(stderr, "Error: cannot claim interface: %s\n", libusb_error_name(ret));
        return ret;
    }

    int status = 0;
    size_t sent = 0;
    while(sent < size)
    {
        int xfered = 0;
        int len = (int)MIN(size - sent, (size_t)xfer_size);
        ret = libusb_bulk_transfer(dev, 1, data + sent, len, &xfered, 1000);
        if(ret < 0)
        {
            fprintf(stderr, "transfer error at send offset %zu: %s\n", sent, libusb_error_name(ret));
            status = 1;
            break;
        }
        if(xfered <= 0)
        {
            fprintf(stderr, "empty transfer at step offset %zu\n", sent);
            status = 2;
            break;
        }
        sent += (size_t)xfered;
    }
    libusb_release_interface(dev, 0);
    return status;
}

static void usage(int exit_code)
{
    printf("sbloader [options] file\n");
    printf("options:\n");
    printf("  -h/-?/--help    Display this help\n");
    printf("  -d/--debug      Enable debug output\n");
    printf("  -x <size>       Force transfer size\n");
    printf("  -u <vid>:<pid>  Force USB PID and VID\n");
    printf("  -b <bus>:<dev>  Force USB bus and device\n");
    printf("  -p <protocol>   Force protocol ('hid' or 'recovery')\n");
    printf("The following devices are known to this tool:\n");
    for(unsigned i = 0; i < sizeof(g_dev_info) / sizeof(g_dev_info[0]); i++)
    {
        const char *type = "unk";
        if(g_dev_info[i].dev_type == HID_DEVICE)
            type = "hid";
        else if(g_dev_info[i].dev_type == RECOVERY_DEVICE)
            type = "recovery";
        else if(g_dev_info[i].dev_type == PROBE_DEVICE)
            type = "probe";
        printf("  %04x:%04x %s (%d bytes/xfer)\n", g_dev_info[i].vendor_id,
            g_dev_info[i].product_id, type, g_dev_info[i].xfer_size);
    }
    printf("You can select a particular device by USB PID and VID.\n");
    printf("In case this is ambiguous, use bus and device number.\n");
    printf("Protocol is infered if possible and unspecified.\n");
    printf("Transfer size is infered if possible.\n");
    exit(exit_code);
}

static bool dev_match(libusb_device *dev, struct dev_info_t *arg_di,
    int usb_bus, int usb_dev, int *db_idx)
{
    // match bus/dev
    if(usb_bus != -1)
        return libusb_get_bus_number(dev) == usb_bus && libusb_get_device_address(dev) == usb_dev;
    // get device descriptor
    struct libusb_device_descriptor desc;
    if(libusb_get_device_descriptor(dev, &desc))
        return false;
    // match command line vid/pid if specified
    if(arg_di->vendor_id != 0)
        return desc.idVendor == arg_di->vendor_id && desc.idProduct == arg_di->product_id;
    // match known vid/pid
    for(unsigned i = 0; i < sizeof(g_dev_info) / sizeof(g_dev_info[0]); i++)
        if(desc.idVendor == g_dev_info[i].vendor_id && desc.idProduct == g_dev_info[i].product_id)
        {
            if(db_idx)
                *db_idx = i;
            return true;
        }
    return false;
}

static void print_match(libusb_device *dev)
{
    struct libusb_device_descriptor desc;
    if(libusb_get_device_descriptor(dev, &desc))
        printf("????:????");
    else
        printf("%04x:%04x", desc.idVendor, desc.idProduct);
    printf(" @ %d.%d\n", libusb_get_bus_number(dev), libusb_get_device_address(dev));
}

static bool is_hid_dev(struct libusb_config_descriptor *desc)
{
    if(desc->bNumInterfaces != 1)
        return false;
    if(desc->interface[0].num_altsetting != 1)
        return false;
    const struct libusb_interface_descriptor *intf = &desc->interface[0].altsetting[0];
    if(intf->bNumEndpoints != 1)
        return false;
    if(intf->bInterfaceClass != LIBUSB_CLASS_HID  || intf->bInterfaceSubClass != 0 ||
            intf->bInterfaceProtocol != 0)
        return false;
    return true;
}

static bool is_recovery_dev(struct libusb_config_descriptor *desc)
{
    (void) desc;
    return false;
}

static enum dev_type_t probe_protocol(libusb_device_handle *dev)
{
    struct libusb_config_descriptor *desc = NULL;
    if(libusb_get_config_descriptor(libusb_get_device(dev), 0, &desc) != 0)
        return PROBE_DEVICE;
    enum dev_type_t type = PROBE_DEVICE;
    if(is_hid_dev(desc))
        type = HID_DEVICE;
    else if(is_recovery_dev(desc))
        type = RECOVERY_DEVICE;
    libusb_free_config_descriptor(desc);
    return type;
}

struct hid_item_t
{
    int tag;
    int type;
    int total_size;
    int data_offset;
    int data_size;
};

static bool hid_parse_short_item(const uint8_t *buf, int size, struct hid_item_t *item)
{
    if(size <= 0)
        return false;
    item->tag = buf[0] >> 4;
    int bsize = buf[0] & 3;
    item->data_size = (bsize == 3) ? 4 : bsize;
    item->type = (buf[0] >> 2) & 3;
    item->data_offset = 1;
    item->total_size = 1 + item->data_size;
    return size >= item->total_size;
}

static bool hid_parse_item(const uint8_t *buf, int size, struct hid_item_t *item)
{
    if(!hid_parse_short_item(buf, size, item))
        return false;
    /* long item ? */
    if(item->data_size == 2 && item->type == 3 && item->tag == 15)
    {
        item->tag = buf[2];
        item->data_size = buf[1];
        item->data_offset = 3;
        item->total_size = 3 + item->data_size;
        return size >= item->total_size;
    }
    else
        return true;
}

static uint32_t hid_item_udata(const uint8_t *buf, const struct hid_item_t *item)
{
    const uint8_t *p = buf + item->data_offset;
    switch(item->data_size)
    {
        case 1:
            return (uint32_t)p[0];
        case 2:
            return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
        case 4:
            return (uint32_t)p[0] | ((uint32_t)p[1] << 8)
                | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
        default:
            return 0;
    }
}

static int probe_hid_xfer_size(libusb_device_handle *dev)
{
    // FIXME detach kernel and claim interface here ?
    /* get HID descriptor */
    uint8_t buffer[1024];
    int ret = libusb_control_transfer(dev, LIBUSB_ENDPOINT_IN | LIBUSB_RECIPIENT_INTERFACE,
        LIBUSB_REQUEST_GET_DESCRIPTOR, (LIBUSB_DT_REPORT << 8) | 0, 0, buffer,
        sizeof(buffer), 1000);
    if(ret <= 0)
        goto Lerr;
    /* this is not a real parser, since the HID descriptor of the device is
     * mostly trivial, we assume that all reports are made up of one item
     * and simply compute the maximum of report size * report count */
    uint64_t xfer_bits = 0;
    uint32_t report_size = 0;
    uint32_t report_count = 0;
    uint8_t *buf = buffer;
    int size = ret;
    while(size > 0)
    {
        struct hid_item_t item;
        if(!hid_parse_item(buf, size, &item))
            break;
        if(item.type == /*global*/1)
        {
            if(item.tag == /*report count*/9)
                report_count = hid_item_udata(buf, &item);
            if(item.tag == /*report size*/7)
                report_size = hid_item_udata(buf, &item);
        }
        else if(item.type == /*main*/0)
        {
            if(item.tag == /*output*/9)
            {
                uint64_t bits = (uint64_t)report_count * (uint64_t)report_size;
                xfer_bits = MAX(xfer_bits, bits);
            }
        }
        buf += item.total_size;
        size -= item.total_size;
    }
    if(xfer_bits / 8 > (uint64_t)INT_MAX)
        goto Lerr;
    return (int)(xfer_bits / 8);

    Lerr:
    printf("Cannot probe transfer size, using default.\n");
    return 0;
}

static int probe_xfer_size(enum dev_type_t prot, libusb_device_handle *dev)
{
    if(prot == HID_DEVICE)
        return probe_hid_xfer_size(dev);
    printf("Cannot probe transfer size, using default.\n");
    return 0;
}

int main(int argc, char **argv)
{
    if(argc <= 1)
        usage(1);
    struct dev_info_t di = {.vendor_id = 0, .product_id = 0, .xfer_size = 0,
        .dev_type = PROBE_DEVICE};
    int usb_bus = -1;
    int usb_dev = -1;
    int force_xfer_size = 0;
    /* parse command line */
    while(1)
    {
        static struct option long_options[] =
        {
            {"help", no_argument, 0, 'h'},
            {"debug", no_argument, 0, 'd'},
            {0, 0, 0, 0}
        };

        int c = getopt_long(argc, argv, "h?dx:u:b:p:", long_options, NULL);
        if(c == -1)
            break;
        switch(c)
        {
            case -1:
                break;
            case 'd':
                g_debug = true;
                break;
            case 'h':
                usage(0);
                break;
            case '?':
                usage(1);
                break;
            case 'x':
            {
                char *end;
                errno = 0;
                unsigned long val = strtoul(optarg, &end, 0);
                if(errno != 0 || end == optarg || *end != '\0' || val == 0 || val > (unsigned long)INT_MAX)
                {
                    fprintf(stderr, "Invalid transfer size!\n");
                    return 2;
                }
                force_xfer_size = (int)val;
                break;
            }
            case 'u':
            {
                char *end;
                errno = 0;
                unsigned long vid = strtoul(optarg, &end, 16);
                if(errno != 0 || end == optarg || *end != ':' || vid > 0xffff)
                {
                    fprintf(stderr, "Invalid USB VID!\n");
                    return 3;
                }
                char *pid_str = end + 1;
                errno = 0;
                unsigned long pid = strtoul(pid_str, &end, 16);
                if(errno != 0 || end == pid_str || *end != '\0' || pid > 0xffff)
                {
                    fprintf(stderr, "Invalid USB PID!\n");
                    return 4;
                }
                di.vendor_id = (uint16_t)vid;
                di.product_id = (uint16_t)pid;
                break;
            }
            case 'b':
            {
                char *end;
                errno = 0;
                long bus = strtol(optarg, &end, 0);
                if(errno != 0 || end == optarg || *end != ':' || bus < 0 || bus > 255)
                {
                    fprintf(stderr, "Invalid USB bus!\n");
                    return 5;
                }
                char *dev_str = end + 1;
                errno = 0;
                long dev_addr = strtol(dev_str, &end, 0);
                if(errno != 0 || end == dev_str || *end != '\0' || dev_addr < 0 || dev_addr > 255)
                {
                    fprintf(stderr, "Invalid USB device!\n");
                    return 6;
                }
                usb_bus = (int)bus;
                usb_dev = (int)dev_addr;
                break;
            }
            case 'p':
                if(strcmp(optarg, "hid") == 0)
                    di.dev_type = HID_DEVICE;
                else if(strcmp(optarg, "recovery") == 0)
                    di.dev_type = RECOVERY_DEVICE;
                else
                {
                    fprintf(stderr, "Invalid protocol!\n");
                    return 7;
                }
                break;
            default:
                fprintf(stderr, "Internal error: unknown option '%c'\n", c);
                abort();
        }
    }

    if(optind + 1 != argc)
        usage(1);
    const char *filename = argv[optind];

    int exit_code = 0;
    bool usb_inited = false;
    libusb_device_handle *dev = NULL;
    uint8_t *file_buf = NULL;
    int db_idx = -1;

    /* lookup device */
    if(libusb_init(NULL) < 0)
    {
        fprintf(stderr, "Cannot initialize libusb\n");
        return 1;
    }
    usb_inited = true;
#if defined(LIBUSB_API_VERSION) && (LIBUSB_API_VERSION >= 0x01000106)
    libusb_set_option(NULL, LIBUSB_OPTION_LOG_LEVEL,
        g_debug ? LIBUSB_LOG_LEVEL_DEBUG : LIBUSB_LOG_LEVEL_INFO);
#else
    libusb_set_debug(NULL, g_debug ? 4 : 3);
#endif

    libusb_device **list = NULL;
    ssize_t list_size = libusb_get_device_list(NULL, &list);
    if(list_size < 0)
    {
        fprintf(stderr, "Cannot get USB device list: %s\n", libusb_error_name((int)list_size));
        exit_code = 1;
        goto Lcleanup;
    }

    {
        libusb_device *mdev = NULL;
        int nr_matches = 0;
        for(ssize_t i = 0; i < list_size; i++)
        {
            // match bus/dev if specified
            if(dev_match(list[i], &di, usb_bus, usb_dev, &db_idx))
            {
                mdev = list[i];
                nr_matches++;
            }
        }
        if(nr_matches == 0)
        {
            fprintf(stderr, "No device found\n");
            libusb_free_device_list(list, 1);
            exit_code = 8;
            goto Lcleanup;
        }
        if(nr_matches > 1)
        {
            fprintf(stderr, "Several devices match the specified parameters:\n");
            for(ssize_t i = 0; i < list_size; i++)
            {
                // match bus/dev if specified
                if(dev_match(list[i], &di, usb_bus, usb_dev, NULL))
                {
                    printf("  ");
                    print_match(list[i]);
                }
            }
            fprintf(stderr, "Aborting: please select a single device with -u <vid>:<pid> or -b <bus>:<dev>.\n");
            libusb_free_device_list(list, 1);
            exit_code = 9;
            goto Lcleanup;
        }
        printf("Device: ");
        print_match(mdev);
        int open_ret = libusb_open(mdev, &dev);
        libusb_free_device_list(list, 1);
        if(open_ret != 0 || dev == NULL)
        {
            fprintf(stderr, "Cannot open device: %s\n", libusb_error_name(open_ret));
            exit_code = 1;
            goto Lcleanup;
        }
    }

    /* get protocol */
    enum dev_type_t dev_type = di.dev_type;
    int xfer_size = di.xfer_size;
    if(db_idx >= 0)
    {
        if(dev_type == PROBE_DEVICE)
            dev_type = g_dev_info[db_idx].dev_type;
        xfer_size = g_dev_info[db_idx].xfer_size;
    }
    if(dev_type == PROBE_DEVICE)
    {
        dev_type = probe_protocol(dev);
        if(dev_type == PROBE_DEVICE)
        {
            fprintf(stderr, "Cannot probe protocol, please specify it on command line.\n");
            exit_code = 11;
            goto Lcleanup;
        }
    }
    /* if not forced, try to probe transfer size */
    if(force_xfer_size == 0)
        force_xfer_size = probe_xfer_size(dev_type, dev);
    /* make a decision */
    if(force_xfer_size > 0)
        xfer_size = force_xfer_size;
    else if(xfer_size == 0)
    {
        fprintf(stderr, "Cannot probe transfer size, please specify it on the command line.\n");
        exit_code = 10;
        goto Lcleanup;
    }

    /* open file */
    FILE *f = fopen(filename, "rb");
    if(f == NULL)
    {
        perror("Cannot open file");
        exit_code = 1;
        goto Lcleanup;
    }
    if(fseek(f, 0, SEEK_END) != 0)
    {
        perror("Cannot seek file");
        fclose(f);
        exit_code = 1;
        goto Lcleanup;
    }
    long file_len = ftell(f);
    if(file_len < 0)
    {
        perror("Cannot determine file size");
        fclose(f);
        exit_code = 1;
        goto Lcleanup;
    }
    if(file_len == 0)
    {
        fprintf(stderr, "Error: firmware file is empty\n");
        fclose(f);
        exit_code = 1;
        goto Lcleanup;
    }
    if(fseek(f, 0, SEEK_SET) != 0)
    {
        perror("Cannot seek file");
        fclose(f);
        exit_code = 1;
        goto Lcleanup;
    }
    size_t size = (size_t)file_len;
    if(size > UINT32_MAX)
    {
        fprintf(stderr, "Error: firmware file is too large\n");
        fclose(f);
        exit_code = 1;
        goto Lcleanup;
    }

    printf("Transfer size: %d\n", xfer_size);
    size_t nr_xfers_sz = (size + (size_t)xfer_size - 1) / (size_t)xfer_size;
    if(nr_xfers_sz > (size_t)INT_MAX || nr_xfers_sz > SIZE_MAX / (size_t)xfer_size)
    {
        fprintf(stderr, "Error: transfer count overflow\n");
        fclose(f);
        exit_code = 1;
        goto Lcleanup;
    }
    int nr_xfers = (int)nr_xfers_sz;
    size_t alloc_size = nr_xfers_sz * (size_t)xfer_size;
    file_buf = malloc(alloc_size);
    if(file_buf == NULL)
    {
        fprintf(stderr, "Error: out of memory allocating firmware buffer\n");
        fclose(f);
        exit_code = 1;
        goto Lcleanup;
    }
    memset(file_buf, 0xff, alloc_size); // pad with 0xff
    if(fread(file_buf, 1, size, f) != size)
    {
        perror("read error");
        fclose(f);
        exit_code = 1;
        goto Lcleanup;
    }
    fclose(f);

    /* send file */
    int send_ret;
    switch(dev_type)
    {
        case HID_DEVICE:
            send_ret = send_hid(dev, xfer_size, file_buf, size, nr_xfers);
            break;
        case RECOVERY_DEVICE:
            send_ret = send_recovery(dev, xfer_size, file_buf, size, nr_xfers);
            break;
        default:
            fprintf(stderr, "unknown device type\n");
            send_ret = -1;
            break;
    }
    if(send_ret != 0)
        exit_code = 1;

    Lcleanup:
    free(file_buf);
    if(dev != NULL)
        libusb_close(dev);
    if(usb_inited)
        libusb_exit(NULL);

    return exit_code;
}

