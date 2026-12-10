// Compile the driver here to exercise its private attach, transfer and close paths.
#undef NDEBUG
#include "../driver_vive.c"
#include "../survive_private.h"
#include <unistd.h>

// One simulated device per test. A completed transfer can still be awaiting
// dispatch even though libusb_cancel_transfer can no longer find it.
static struct {
	struct libusb_transfer *pending, *ready;
	unsigned deadline;
} reads[256];
static unsigned now_ms, allocated, closed;
static bool fail_alloc, fail_submit;
static struct SurviveUSBInfo *device;

struct libusb_transfer *libusb_alloc_transfer(int iso_packets) {
	if (fail_alloc)
		return NULL;
	allocated++;
	return calloc(1, sizeof(struct libusb_transfer));
}

void libusb_free_transfer(struct libusb_transfer *tx) {
	assert(allocated && reads[tx->endpoint].pending != tx && reads[tx->endpoint].ready != tx);
	allocated--;
	free(tx);
}

int libusb_submit_transfer(struct libusb_transfer *tx) {
	unsigned ep = tx->endpoint;
	assert(!reads[ep].pending && !reads[ep].ready);
	if (fail_submit)
		return LIBUSB_ERROR_IO;
	reads[ep].pending = tx;
	reads[ep].deadline = tx->timeout ? now_ms + tx->timeout : 0;
	return 0;
}

static void complete(unsigned ep, enum libusb_transfer_status status) {
	struct libusb_transfer *tx = reads[ep].pending;
	assert(tx);
	reads[ep].pending = NULL;
	tx->status = status;
	reads[ep].ready = tx;
}

int libusb_cancel_transfer(struct libusb_transfer *tx) {
	if (reads[tx->endpoint].pending != tx)
		return LIBUSB_ERROR_NOT_FOUND;
	complete(tx->endpoint, LIBUSB_TRANSFER_CANCELLED);
	return 0;
}

int libusb_handle_events(libusb_context *ctx) {
	for (unsigned ep = 0; ep < 256; ep++) {
		struct libusb_transfer *tx = reads[ep].ready;
		if (tx) {
			reads[ep].ready = NULL;
			tx->callback(tx);
			return 0;
		}
	}
	fprintf(stderr, "No callbacks left: active_transfers=%zu request_close=%d\n",
			device->active_transfers, device->request_close);
	pause(); // A real event wait would block here. CTest enforces the five-second deadline.
	return 0;
}

static void advance(unsigned ms) {
	unsigned end = now_ms + ms;
	while (now_ms < end) {
		now_ms++;
		for (unsigned ep = 0; ep < 256; ep++) {
			if (reads[ep].pending && reads[ep].deadline == now_ms) {
				complete(ep, LIBUSB_TRANSFER_TIMED_OUT);
				libusb_handle_events(NULL);
			}
		}
	}
}

int libusb_clear_halt(libusb_device_handle *h, unsigned char ep) { return 0; }
int libusb_release_interface(libusb_device_handle *h, int iface) { return 0; }
void libusb_hotplug_deregister_callback(libusb_context *ctx, libusb_hotplug_callback_handle h) {}
void libusb_exit(libusb_context *ctx) {}
libusb_device *libusb_get_device(libusb_device_handle *h) { return NULL; }
void libusb_close(libusb_device_handle *h) {
	assert(!allocated && !device->active_transfers && !device->request_reopen);
	closed++;
}

static void ignore_packet(uint64_t time, SurviveUSBInterface *iface) {}

static void packet(unsigned ep, bool pressed) {
	struct libusb_transfer *tx = reads[ep].pending;
	assert(tx);
	memset(tx->buffer, 0, tx->length);
	if (ep == 0x84) {
		// Wired tracker user input report, system button at bit 13.
		tx->buffer[0] = 1;
		tx->buffer[2] = 1;
		tx->buffer[9] = pressed ? 0x20 : 0;
	}
	tx->actual_length = tx->length;
	complete(ep, LIBUSB_TRANSFER_COMPLETED);
	libusb_handle_events(NULL);
}

int main(int argc, char **argv) {
	assert(argc == 2);
	const char *test = argv[1];
	struct SurviveContext_private priv = {.poll_sema = OGCreateSema()};
	config_entry hz = {.tag = "usb-hz-output", .type = CONFIG_UINT32};
	config_group config = {.config_entries = &hz, .used_entries = 1, .write_lock = OGCreateMutex()};
	SurviveContext ctx = {.private_members = &priv, .temporary_config_values = &config};
	ctx.buttonQueue.buttonservicesem = OGCreateSema();
	survive_install_printf_fn(&ctx, NULL);
	SurviveViveData *sv = calloc(1, sizeof(*sv));
	sv->ctx = &ctx;
	survive_attach_configi(&ctx, SECONDS_PER_HZ_OUTPUT_TAG, &sv->seconds_per_hz_output);
	device = sv->udev[sv->udev_cnt++] = calloc(1, sizeof(*device));
	device->viveData = sv;
	device->nextCfgSubmitTime = -1;
	SurviveObject tracker = {.ctx = &ctx, .driver = device, .conf = "{}", .object_type = SURVIVE_OBJECT_TYPE_OTHER,
							 .object_subtype = SURVIVE_OBJECT_SUBTYPE_TRACKER_GEN2};
	device->so = &tracker;
	bool rf = !strcmp(test, "rf");
	const struct DeviceInfo *info = KnownDeviceTypes;
	while (info->name && (info->vid != 0x28de || info->pid != (rf ? 0x2101 : 0x2300)))
		info++;
	assert(info->name);
	device->device_info = info;
	fail_alloc = !strcmp(test, "alloc");
	fail_submit = !strcmp(test, "submit");
	bool configuring = !strncmp(test, "config", 6);
	for (const struct Endpoint_t *ep = info->endpoints; ep->name && !configuring && strcmp(test, "empty"); ep++) {
		int rc = AttachInterface(sv, device, ep, NULL, ep->num == 0x84 ? survive_data_cb_locked : ignore_packet);
		assert((rc != 0) == (fail_alloc || fail_submit));
	}

	if (!strcmp(test, "config-alloc")) {
		device->nextCfgSubmitTime = 0;
		fail_alloc = true;
		assert(survive_start_get_config(sv, device, 0) != 0);
		assert(device->nextCfgSubmitTime < 0 && device->request_close);
	} else if (configuring) {
		assert(survive_start_get_config(sv, device, 0) == 0);
		if (!strcmp(test, "config-active"))
			assert(survive_config_submit(device) == 0);
		fail_submit = true;
		if (!strcmp(test, "config-fail")) {
			device->nextCfgSubmitTime = 0;
			survive_config_poll(device);
			assert(!allocated && !device->cfg_user && !device->active_transfers);
		}
	} else if (!strcmp(test, "quiet") || !strcmp(test, "late")) {
		packet(0x84, false);
		advance(5000);
		fprintf(stderr, "After quiet interval: Buttons pending=%d\n", reads[0x84].pending != NULL);
		assert(!device->request_reopen && !survive_input_event_count(&ctx));
		if (!strcmp(test, "late")) {
			packet(0x84, true);
			assert(survive_input_event_count(&ctx) == 1);
			assert(ctx.buttonQueue.entry[0].eventType == SURVIVE_INPUT_EVENT_BUTTON_DOWN);
			assert(ctx.buttonQueue.entry[0].buttonId == SURVIVE_BUTTON_SYSTEM);
		}
	} else if (!strcmp(test, "queued")) {
		complete(0x84, LIBUSB_TRANSFER_COMPLETED);
	} else if (!strcmp(test, "disconnect")) {
		complete(0x81, LIBUSB_TRANSFER_NO_DEVICE);
		libusb_handle_events(NULL);
		assert(!device->request_reopen && !reads[0x83].pending && !reads[0x84].pending);
	} else if (!strcmp(test, "transient")) {
		complete(0x81, LIBUSB_TRANSFER_ERROR);
		libusb_handle_events(NULL);
		assert(reads[0x81].pending && device->active_transfers == 3);
	} else if (rf || !strcmp(test, "wired") || !strcmp(test, "retry")) {
		packet(0x81, false);
		fail_submit = !strcmp(test, "retry");
		advance(1000);
		if (fail_submit) {
			assert(!reads[0x81].pending && !device->interfaces[0].transfer);
		} else {
			if (!rf) {
				assert(reads[0x81].pending && device->active_transfers == 3);
				packet(0x81, false); // A good packet resets the timeout streak.
				advance(2000);
				assert(reads[0x81].pending && !device->request_reopen && device->active_transfers == 3);
				advance(1000);
			}
			assert(device->request_reopen && !reads[0x81].pending);
		}
	} else {
		assert(!device->active_transfers && !allocated);
	}

	assert(survive_vive_close(&ctx, sv) == 0);
	assert(closed == 1 && !allocated);
	OGDeleteMutex(config.write_lock);
	OGDeleteSema(ctx.buttonQueue.buttonservicesem);
	OGDeleteSema(priv.poll_sema);
	return 0;
}
