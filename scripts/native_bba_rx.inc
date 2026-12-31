/* DolphinDotNet replacement for libogc2 gcif.c's receive loop.
 * Dolphin uses RHBP as the last page, not the page following the ring.
 * Page zero holds registers, and 0x1000 is outside the adapter. */
#define BBA_INIT_RHBP 0x0f

static void __bba_recv_init(void);

static int bba_rx_page(u16 page)
{
    return page >= BBA_INIT_BP && page <= BBA_INIT_RHBP;
}

static void bba_receive_frames(struct netif *dev, u32 budget)
{
    u16 read = bba_in12(BBA_RRP);
    while (budget-- != 0) {
        u16 write = bba_in12(BBA_RWP);
        /* Dolphin raises another RX interrupt while the pointers differ.
         * Never leave a bad producer cursor or a failed allocation pending. */
        if (!bba_rx_page(write)) {
            bba_out8(BBA_NCRA, 0);
            __bba_recv_init();
            break;
        }
        if (read == write) break;
        if (!bba_rx_page(read)) {
            bba_out12(BBA_RRP, write);
            break;
        }

        u32 header = 0;
        bba_ins(read << 8, &header, sizeof(header));
        le32_to_cpus(&header);
        u16 next = header & 0xfff;
        u16 length = (header >> 12) & 0xfff; /* includes the four-byte header */
        u8 status = header >> 24;
        /* The next page must advance toward the observed producer, including
         * across a wrap. Even a cycle of otherwise valid pages must drain. */
        int pending = read < write ? (next > read && next <= write)
                                   : (next > read || next <= write);
        if (!bba_rx_page(next) || !pending || length < sizeof(header) + 14 ||
            length > BBA_RX_MAX_PACKET_SIZE) {
            /* No trustworthy next descriptor. Drop the pending batch rather
             * than retrying the same page forever inside the EXI interrupt. */
            bba_out12(BBA_RRP, write);
            break;
        }

        if (status & (BBA_RX_STATUS_RERR | BBA_RX_STATUS_FAE)) {
            __bba_rx_err(status, dev->state);
        } else {
            struct pbuf *p = pbuf_alloc(PBUF_RAW, length - sizeof(header), PBUF_POOL);
            if (!p) {
                bba_out12(BBA_RRP, write);
                break;
            }
            u16 pos = (read << 8) + sizeof(header);
            /* Some adapters wrap before RHBP. The page after a wrapped
             * frame identifies which end the producer actually used. */
            u16 limit = (BBA_INIT_RHBP + 1) << 8;
            u16 pages = (length + 255) >> 8;
            if (read < BBA_INIT_RHBP && next < read &&
                read + pages - next == BBA_INIT_RHBP - BBA_INIT_BP)
                limit = BBA_INIT_RHBP << 8;

            for (struct pbuf *part = p; part; part = part->next) {
                u8 *dst = part->payload;
                u16 left = part->len;
                while (left) {
                    if (pos == limit) pos = BBA_INIT_BP << 8;
                    u16 chunk = left < limit - pos ? left : limit - pos;
                    bba_select();
                    bba_insregister(pos);
                    bba_insdata(dst, chunk);
                    bba_deselect();
                    dst += chunk;
                    pos += chunk;
                    left -= chunk;
                }
            }
            dev->input(p, dev);
        }
        read = next;
        bba_out12(BBA_RRP, read);
    }
}
