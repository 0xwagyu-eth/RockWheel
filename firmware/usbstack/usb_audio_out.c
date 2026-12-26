/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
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
#include "config.h"
#include "system.h"
#include "acclog.h"
#include "audio.h"
#include "pcm.h"
#include "pcm_sink.h"
#include "usb_acclog.h"
#include "usb_audio_def.h"
#include "usb_audio_out.h"
#include "usb_core.h"
#include "usb_drv.h"
#include "iap/audio.h"

#define PACKET_SIZE 192 /* a millisecond at 48 kHz, the most (iap/audio.c) */
#define FIRST_RATE  48000

static struct usb_class_driver_ep_allocation ep_allocs[] = {
    {.type = USB_ENDPOINT_XFER_ISOC, .dir = DIR_IN, .optional = false, .mps = PACKET_SIZE},
};
#define EP_IN ep_allocs[0].ep

enum { TERMINAL_IN = 1, TERMINAL_OUT };

/* interface 0, audio control: a stereo input, to the stream */
static struct usb_interface_descriptor control_desc = {
    .bLength            = USB_DT_INTERFACE_SIZE,
    .bDescriptorType    = USB_DT_INTERFACE,
    .bNumEndpoints      = 0,
    .bInterfaceClass    = USB_CLASS_AUDIO,
    .bInterfaceSubClass = USB_SUBCLASS_AUDIO_CONTROL,
};

static struct usb_ac_header control_header = {
    .bLength            = USB_AC_SIZEOF_HEADER(1),
    .bDescriptorType    = USB_DT_CS_INTERFACE,
    .bDescriptorSubType = USB_AC_HEADER,
    .bcdADC             = 0x0100,
    .bInCollection      = 1,
    .baInterfaceNr      = {0}, /* dynamic */
};

static const struct usb_ac_input_terminal input_terminal = {
    .bLength            = sizeof(struct usb_ac_input_terminal),
    .bDescriptorType    = USB_DT_CS_INTERFACE,
    .bDescriptorSubType = USB_AC_INPUT_TERMINAL,
    .bTerminalId        = TERMINAL_IN,
    .wTerminalType      = USB_AC_INPUT_TERMINAL_MICROPHONE,
    .bNrChannels        = 2,
    .wChannelConfig     = USB_AC_CHANNELS_LEFT_RIGHT_FRONT,
};

static const struct usb_ac_output_terminal output_terminal = {
    .bLength            = sizeof(struct usb_ac_output_terminal),
    .bDescriptorType    = USB_DT_CS_INTERFACE,
    .bDescriptorSubType = USB_AC_OUTPUT_TERMINAL,
    .bTerminalId        = TERMINAL_OUT,
    .wTerminalType      = USB_AC_TERMINAL_STREAMING,
    .bSourceId          = TERMINAL_IN,
};

/* interface 1, the stream: alternate setting 0 closed, 1 open */
static struct usb_interface_descriptor stream_desc = {
    .bLength            = USB_DT_INTERFACE_SIZE,
    .bDescriptorType    = USB_DT_INTERFACE,
    .bInterfaceClass    = USB_CLASS_AUDIO,
    .bInterfaceSubClass = USB_SUBCLASS_AUDIO_STREAMING,
};

static const struct usb_as_interface stream_header = {
    .bLength            = sizeof(struct usb_as_interface),
    .bDescriptorType    = USB_DT_CS_INTERFACE,
    .bDescriptorSubType = USB_AS_GENERAL,
    .bTerminalLink      = TERMINAL_OUT,
    .bDelay             = 1,
    .wFormatTag         = USB_AS_FORMAT_TYPE_I_PCM,
};

static const struct usb_as_format_type_i_discrete stream_format = {
    .bLength            = USB_AS_SIZEOF_FORMAT_TYPE_I_DISCRETE(3),
    .bDescriptorType    = USB_DT_CS_INTERFACE,
    .bDescriptorSubType = USB_AS_FORMAT_TYPE,
    .bFormatType        = USB_AS_FORMAT_TYPE_I,
    .bNrChannels        = 2,
    .bSubframeSize      = 2,
    .bBitResolution     = 16,
    .bSamFreqType       = 3,
    .tSamFreq           = {
        {0x00, 0x7D, 0x00}, /* 32000 */
        {0x44, 0xAC, 0x00}, /* 44100 */
        {0x80, 0xBB, 0x00}, /* 48000 */
    },
};

/* synchronous: the music is taken at the pace of the host's frames */
static struct usb_as_iso_audio_endpoint stream_endpoint = {
    .bLength          = USB_DT_ENDPOINT_AUDIO_SIZE,
    .bDescriptorType  = USB_DT_ENDPOINT,
    .bmAttributes     = USB_ENDPOINT_XFER_ISOC | USB_ENDPOINT_SYNC_SYNC,
    .wMaxPacketSize   = PACKET_SIZE,
    .bInterval        = 1,
};

static const struct usb_as_iso_ctrldata_endpoint stream_endpoint_audio = {
    .bLength            = sizeof(struct usb_as_iso_ctrldata_endpoint),
    .bDescriptorType    = USB_DT_CS_ENDPOINT,
    .bDescriptorSubType = USB_AS_EP_GENERAL,
    .bmAttributes       = USB_AS_EP_CS_SAMPLING_FREQ_CTL,
};

static int      control_interface;
static int      stream_interface;
static int      stream_alt;
static uint32_t stream_rate;

/* the stream's notes in the accessory log, for a speaker that stays silent: a
 * host may open and close it without end */
#define NOTES 24
static int notes_left;
#define note(...) \
    do { if(notes_left > 0) { notes_left--; acclog_note(__VA_ARGS__); } } while(0)

static void audio_out_init(void) {
    notes_left = NOTES;
}

static int audio_out_set_first_interface(int interface) {
    control_interface = interface;
    stream_interface  = interface + 1;
    /* at the host's first request: all it asks is kept in the log, though it
     * may never choose the configuration */
    usb_acclog_keep();
    return interface + 2;
}

#define PACK_DESC(desc) pack_data(&dest, &desc, ((const struct usb_descriptor_header*)&desc)->bLength)

static int audio_out_get_config_descriptor(unsigned char* dest, int max_packet_size) {
    (void)max_packet_size;
    const unsigned char* const start = dest;

    control_desc.bInterfaceNumber   = control_interface;
    control_header.baInterfaceNr[0] = stream_interface;
    control_header.wTotalLength     = control_header.bLength + input_terminal.bLength + output_terminal.bLength;
    PACK_DESC(control_desc);
    PACK_DESC(control_header);
    PACK_DESC(input_terminal);
    PACK_DESC(output_terminal);

    stream_desc.bInterfaceNumber  = stream_interface;
    stream_desc.bAlternateSetting = 0;
    stream_desc.bNumEndpoints     = 0;
    PACK_DESC(stream_desc);
    stream_desc.bAlternateSetting = 1;
    stream_desc.bNumEndpoints     = 1;
    PACK_DESC(stream_desc);
    PACK_DESC(stream_header);
    PACK_DESC(stream_format);
    stream_endpoint.bEndpointAddress = EP_IN;
    PACK_DESC(stream_endpoint);
    PACK_DESC(stream_endpoint_audio);
    return dest - start;
}

static int audio_out_init_connection(void) {
    stream_alt  = 0;
    stream_rate = FIRST_RATE;
    return plain_audio_init(EP_IN, stream_rate) ? 0 : -1;
}

static void audio_out_disconnect(void) {
    /* the cable pulled as it plays: paused, as with headphones */
    if(pcm_current_sink() == PCM_SINK_IAP) {
        audio_pause();
    }
    plain_audio_deinit();
    stream_alt = 0;
}

static bool audio_out_fast_transfer_complete(int ep, int dir, int status, int length) {
    (void)status;
    (void)length;
    return (ep | dir) == EP_IN;
}

static int audio_out_set_interface(int interface, int alt) {
    if(interface == control_interface) {
        return alt == 0 ? 0 : -1;
    }
    if(interface != stream_interface || alt < 0 || alt > 1) {
        return -1;
    }
    if(!(alt ? plain_audio_open() : plain_audio_close())) {
        return -1;
    }
    stream_alt = alt;
    note("usb audio out: %s, %lu Hz", alt ? "opened" : "closed", (unsigned long)stream_rate);
    return 0;
}

static int audio_out_get_interface(int interface) {
    return interface == control_interface ? 0 : interface == stream_interface ? stream_alt : -1;
}

/* the one control there is, the rate, of the stream's endpoint */
static bool audio_out_control_request(struct usb_ctrlrequest* req, uint8_t* reqdata, size_t reqdata_size) {
    (void)reqdata_size;
    if((req->bRequestType & USB_RECIP_MASK) != USB_RECIP_ENDPOINT ||
       (req->bRequestType & USB_TYPE_MASK) != USB_TYPE_CLASS ||
       (req->wIndex & 0xff) != EP_IN ||
       (req->wValue >> 8) != USB_AS_EP_CS_SAMPLING_FREQ_CTL ||
       req->wLength != 3) {
        return false; /* STALLed */
    }
    switch(req->bRequest) {
    case USB_AC_SET_CUR: {
        const uint32_t rate = reqdata[0] | (reqdata[1] << 8) | (reqdata[2] << 16);
        if(!plain_audio_set_sampr(rate)) {
            note("usb audio out: %lu Hz refused", (unsigned long)rate);
            return false;
        }
        if(rate != stream_rate) {
            note("usb audio out: set to %lu Hz", (unsigned long)rate);
        }
        stream_rate = rate;
        usb_core_control_response(USB_CONTROL_ACK, NULL, 0);
        return true;
    }
    case USB_AC_GET_CUR:
        reqdata[0] = stream_rate & 0xff;
        reqdata[1] = (stream_rate >> 8) & 0xff;
        reqdata[2] = (stream_rate >> 16) & 0xff;
        usb_core_control_response(USB_CONTROL_ACK, reqdata, 3);
        return true;
    }
    return false;
}

struct usb_class_driver usb_cdrv_audio_out = {
    .needs_exclusive_storage = false,
    .needs_cpu_boost         = true,
    .config                  = 1,
    .ep_allocs_size          = ARRAYLEN(ep_allocs),
    .ep_allocs               = ep_allocs,
    .set_first_interface     = audio_out_set_first_interface,
    .get_config_descriptor   = audio_out_get_config_descriptor,
    .init_connection         = audio_out_init_connection,
    .init                    = audio_out_init,
    .disconnect              = audio_out_disconnect,
    .fast_transfer_complete  = audio_out_fast_transfer_complete,
    .control_request         = audio_out_control_request,
    .set_interface           = audio_out_set_interface,
    .get_interface           = audio_out_get_interface,
};
