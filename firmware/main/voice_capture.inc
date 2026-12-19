static bool flush_capture(void) {
    int first=consumed, available=produced-first;
    if (!available) return true;
    int index=first%CAPTURE_QUEUE;
    int count=CAPTURE_QUEUE-index;
    if (count>available) count=available;
    if (!storage_write(capture_queue[index],count*FRAME_BYTES)) return false;
    consumed=first+count;
    return true;
}

static void select_capture_storage(void) {
    capture_queue=malloc(CAPTURE_QUEUE*sizeof *capture_queue);
    if (capture_queue && storage_begin()) { free(capture_queue); capture_queue=NULL; }
    produced=consumed=0;
}

static bool prepare_upload(void) {
    if (!capture_queue) return true;
    while (consumed<produced) if (!flush_capture()) return false;
    uint8_t scratch[512];
    return storage_verify(scratch,sizeof scratch,voice_cancelled);
}
