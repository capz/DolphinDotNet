"""Correct the receive ring in the pinned libogc2 broadband adapter driver."""
import hashlib
from pathlib import Path


DRIVER_SHA256 = '8bdbbde33db59d41e0baf76c8ee679dc7506986e1c989475bcc8b86d52eb5759'


def patch_driver(tree: Path) -> None:
    driver = tree / 'lwip/arch/gc/netif/gcif.c'
    text = driver.read_text()
    if hashlib.sha256(text.encode()).hexdigest() != DRIVER_SHA256:
        raise ValueError('Review changed libogc2 BBA receive driver')
    text = text.replace('#define BBA_INIT_RHBP\t0x10', '').replace('static struct bba_descr cur_descr;', '')
    start = text.index('static err_t bba_start_rx(')
    finish = text.index('if(priv->flag&BBA_IR_RBFI)', start)
    # Keep the original buffer-full interrupt rearm after each receive batch.
    text = text[:start] + """static err_t bba_start_rx(struct netif *dev,u32 budget)
{
    struct bba_priv *priv = dev->state;
    bba_receive_frames(dev, budget);
    """ + text[finish:]
    receive = Path(__file__).with_name('native_bba_rx.inc').read_text()
    driver.write_text(text.replace('static void __bba_recv_init()', receive + 'static void __bba_recv_init()'))
