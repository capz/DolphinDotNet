/* Run the SDK driver's actual receive loop against a bounded EXI fixture. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
enum { BBA_NCRA = 0, BBA_INIT_BP = 1, BBA_RX_MAX_PACKET_SIZE = 2048, BBA_RWP = 0x16, BBA_RRP = 0x18,
       BBA_RX_STATUS_RERR = 128, BBA_RX_STATUS_FAE = 4, PBUF_RAW, PBUF_POOL };
struct pbuf { struct pbuf *next; u8 *payload; u16 len; };
struct netif { void *state; void (*input)(struct pbuf *, struct netif *); };

static u8 ring[4096], packet[2048], expected[2048];
static u16 rrp, rwp, address, split, payload_size;
static unsigned descriptors, delivered, errors, transfers;
static int selected, no_memory, stopped;

static void bba_out8(int reg, int value) { assert(reg == BBA_NCRA && value == 0); stopped = 1; }
static void __bba_recv_init(void) { assert(stopped); rrp = rwp = 1; stopped = 0; }

static u16 bba_in12(int reg) { return reg == BBA_RRP ? rrp : rwp; }
static void bba_out12(int reg, u16 page)
{
    assert(reg == BBA_RRP && page >= 1 && page <= 15);
    rrp = page;
}
static void bba_ins(u32 pos, u32 *header, u32 size)
{
    assert(size == 4 && pos >= 256 && pos + size <= sizeof(ring));
    memcpy(header, ring + pos, size);
    descriptors++;
}
static void le32_to_cpus(u32 *header) { (void)header; } /* native fixture writes host words */
static void bba_select(void) { assert(!selected); selected = 1; }
static void bba_deselect(void) { assert(selected); selected = 0; }
static void bba_insregister(u16 pos) { assert(selected); address = pos; }
static void bba_insdata(u8 *dst, u16 len)
{
    assert(selected && len && address >= 256 && address + len <= sizeof(ring));
    memcpy(dst, ring + address, len);
    transfers++;
}
static void __bba_rx_err(u8 status, void *state) { assert(status && !state); errors++; }
static struct pbuf *pbuf_alloc(int layer, u16 size, int pool)
{
    static struct pbuf head, tail;
    assert(layer == PBUF_RAW && pool == PBUF_POOL && size == payload_size);
    if (no_memory) return NULL;
    assert(split <= size);
    head = (struct pbuf){ split ? &tail : NULL, packet, split ? split : size };
    tail = (struct pbuf){ NULL, packet + split, size - split };
    return &head;
}
static void input(struct pbuf *p, struct netif *dev)
{
    assert(!selected && p->payload == packet && !dev->state);
    assert(!memcmp(packet, expected, payload_size));
    delivered++;
}

#include "../scripts/native_bba_rx.inc"

static struct netif net = { NULL, input };
static void descriptor(u16 page, u16 next, u32 length, u32 status)
{
    u32 header = (status << 24) | (length << 12) | next;
    memcpy(ring + page * 256, &header, 4);
}

static void frame(u16 start, u16 end, u16 bytes, u16 boundary)
{
    memset(packet, 0, sizeof(packet));
    memset(ring, 0, sizeof(ring));
    rrp = start;
    split = boundary;
    payload_size = bytes;
    unsigned pos = start * 256 + 4;
    for (unsigned i = 0; i < bytes; i++) {
        if (pos == end * 256u) pos = 256;
        ring[pos++] = expected[i] = (u8)(i * 13 + 1);
    }
    rwp = (pos + 255) / 256;
    if (rwp == end) rwp = 1;
    descriptor(start, rwp, bytes + 4, 0);
    unsigned before = delivered;
    bba_receive_frames(&net, 32);
    assert(delivered == before + 1 && rrp == rwp);
}

int main(void)
{
    assert(BBA_INIT_RHBP == 15);
    for (u16 start = 1; start <= 15; start++) {
        frame(start, 16, 42, 0); /* unpadded ARP */
        frame(start, 16, 252, 0);
        frame(start, 16, 253, 0);
        frame(start, 16, 1514, 0);
        frame(start, 16, 1514, 252); /* wrap between pbufs */
        frame(start, 16, 1514, 128); /* wrap within the second pbuf */
        if (start < 15) frame(start, 15, 1514, 0);
    }

    /* Stale read page, invalid size, out-of-ring next page, self-loop. */
    unsigned before = descriptors, seen = delivered;
    rrp = 16; rwp = 2;
    bba_receive_frames(&net, 32);
    assert(rrp == 2 && descriptors == before);
    rrp = 1; rwp = 16;
    bba_receive_frames(&net, 32);
    assert(rrp == 1 && rwp == 1 && descriptors == before);
    const u16 bad[][2] = {{2,0}, {2,3}, {2,2049}, {16,64}, {0,64}, {1,64}, {4,64}};
    for (unsigned i = 0; i < sizeof(bad) / sizeof(*bad); i++) {
        rrp = 1; rwp = 3;
        descriptor(1, bad[i][0], bad[i][1], 0);
        bba_receive_frames(&net, 32);
        before++;
        assert(rrp == rwp && descriptors == before && delivered == seen);
    }
    /* A failed frame must advance the cursor and consume interrupt budget. */
    rrp = 1; rwp = 3;
    descriptor(1, 2, 64, BBA_RX_STATUS_RERR);
    descriptor(2, 3, 64, BBA_RX_STATUS_FAE);
    bba_receive_frames(&net, 1);
    assert(rrp == 2 && errors == 1);
    bba_receive_frames(&net, 1);
    assert(rrp == 3 && errors == 2 && delivered == seen);
    rrp = 1; rwp = 3;
    descriptor(1, 2, 64, BBA_RX_STATUS_RERR);
    descriptor(2, 1, 64, BBA_RX_STATUS_RERR);
    bba_receive_frames(&net, 32);
    assert(rrp == rwp && errors == 3 && delivered == seen);
    rrp = 1; rwp = 2;
    no_memory = 1; payload_size = 60;
    descriptor(1, 2, 64, 0);
    bba_receive_frames(&net, 1);
    assert(rrp == rwp && delivered == seen);
    no_memory = 0;
    frame(15, 16, 1514, 0);
    printf("BBA receive passed %u frames and %u bounded transfers, including wrap and recovery.\n",
           delivered, transfers);
}
