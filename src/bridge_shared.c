// bridge_shared.c - see bridge_shared.h
#include "bridge_shared.h"

#include <string.h>

#include "hardware/sync.h"

static src_state_t sources[SRC_COUNT];
static spin_lock_t* lock;

#define BTCMD_QUEUE_LEN 32
static btcmd_t queue[BTCMD_QUEUE_LEN];
static uint32_t q_head, q_tail;  // head = next write, tail = next read

volatile uint32_t core1_heartbeat_ms;
volatile bool bt_pairing_open;

void shared_init(void) {
    lock = spin_lock_instance((uint)spin_lock_claim_unused(true));
    memset(sources, 0, sizeof(sources));
    q_head = q_tail = 0;
}

void src_publish(int src, const src_state_t* st) {
    if (src < 0 || src >= SRC_COUNT)
        return;
    uint32_t save = spin_lock_blocking(lock);
    sources[src] = *st;
    spin_unlock(lock, save);
}

void src_read(int src, src_state_t* out) {
    if (src < 0 || src >= SRC_COUNT) {
        memset(out, 0, sizeof(*out));
        return;
    }
    uint32_t save = spin_lock_blocking(lock);
    *out = sources[src];
    spin_unlock(lock, save);
}

bool btcmd_push(const btcmd_t* c) {
    bool ok = false;
    uint32_t save = spin_lock_blocking(lock);
    if (q_head - q_tail < BTCMD_QUEUE_LEN) {
        queue[q_head % BTCMD_QUEUE_LEN] = *c;
        q_head++;
        ok = true;
    }
    spin_unlock(lock, save);
    return ok;
}

bool btcmd_pop(btcmd_t* c) {
    bool ok = false;
    uint32_t save = spin_lock_blocking(lock);
    if (q_tail != q_head) {
        *c = queue[q_tail % BTCMD_QUEUE_LEN];
        q_tail++;
        ok = true;
    }
    spin_unlock(lock, save);
    return ok;
}
