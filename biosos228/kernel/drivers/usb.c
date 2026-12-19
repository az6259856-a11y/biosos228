// usb.c — USB Mass Storage (Bulk-Only Transport) для UHCI/EHCI.
//
// Общий код (перечисление, BOT, SCSI) не зависит от контроллера.
// Каждый HCD реализует старт, работу с портами и передачу одного пакета.
//
// Ограничение: OHCI/xHCI пока не поддерживаются.
#include <stdint.h>
#include "usb.h"

#define USB_MAX_HC          4
#define USB_MAX_PORTS       8
#define USB_TIMEOUT_US      300000u
#define USB_DELAY_STEP      20u
#define USB_PID_SETUP       0x2D
#define USB_PID_IN          0x69
#define USB_PID_OUT         0xE1
#define USB_REQ_SET_ADDRESS 5
#define USB_REQ_GET_DESC    6
#define USB_REQ_SET_CONFIG  9
#define USB_DT_DEVICE       1
#define USB_DT_CONFIG       2
#define USB_CLASS_MASS      8
#define USB_PROTO_BOT       0x50
#define USB_BOT_RESET       0xFF
#define USB_BOT_GET_MAX_LUN 0xFE

enum hc_type { HC_UHCI = 1, HC_OHCI = 2, HC_EHCI = 3 };

static uint8_t inb(uint16_t port)
{
    uint8_t v;
    __asm__ volatile("inb %1,%0" : "=a"(v) : "Nd"(port));
    return v;
}
static void outw(uint16_t port, uint16_t v)
{
    __asm__ volatile("outw %0,%1" :: "a"(v), "Nd"(port));
}
static uint16_t inw(uint16_t port)
{
    uint16_t v;
    __asm__ volatile("inw %1,%0" : "=a"(v) : "Nd"(port));
    return v;
}
static void outl(uint16_t port, uint32_t v)
{
    __asm__ volatile("outl %0,%1" :: "a"(v), "Nd"(port));
}
static uint32_t inl(uint16_t port)
{
    uint32_t v;
    __asm__ volatile("inl %1,%0" : "=a"(v) : "Nd"(port));
    return v;
}

static void delay_us(uint32_t us)
{
    while (us--) {
        for (volatile int i = 0; i < 4; ++i) (void)inb(0x80);
    }
}

static uint32_t pci_read32(uint8_t bus, uint8_t slot, uint8_t fn, uint8_t off)
{
    uint32_t addr = 0x80000000u | ((uint32_t)bus << 16) |
                    ((uint32_t)slot << 11) | ((uint32_t)fn << 8) |
                    (off & 0xFCu);
    outl(0xCF8, addr);
    return inl(0xCFC);
}
static void pci_write32(uint8_t bus, uint8_t slot, uint8_t fn,
                        uint8_t off, uint32_t value)
{
    uint32_t addr = 0x80000000u | ((uint32_t)bus << 16) |
                    ((uint32_t)slot << 11) | ((uint32_t)fn << 8) |
                    (off & 0xFCu);
    outl(0xCF8, addr);
    outl(0xCFC, value);
}

// ---------- UHCI ----------
#define UHCI_CMD       0x00
#define UHCI_INTR      0x04
#define UHCI_FRNUM     0x06
#define UHCI_FLBASE    0x08
#define UHCI_SOF       0x0C
#define UHCI_PORTSC0   0x10
#define UHCI_CMD_RUN   0x01
#define UHCI_CMD_HCRESET 0x04
#define UHCI_CMD_CF    0x80
#define UHCI_CMD_RW    0x40
#define UHCI_CCS       0x0001
#define UHCI_PED       0x0004
#define UHCI_RESET     0x0020

#define TD_LINK_TERM   0x00000001u
#define TD_LINK_QH     0x00000002u
#define TD_ACTIVE      (1u << 23)
#define UHCI_SETUP     0x2D
#define UHCI_IN        0x69
#define UHCI_OUT       0xE1

// maxlen уже (длина-1); 0x7FF = нулевой пакет
#define TD_TOKEN(pid, addr, ep, toggle, maxlen)                 \
    ((((uint32_t)(maxlen) & 0x7FFu) << 21) |                    \
     ((uint32_t)(toggle) << 19) | ((uint32_t)(ep) << 15) |      \
     ((uint32_t)(addr) << 8) | (uint32_t)(pid))

struct uhci_qh {
    volatile uint32_t horizontal, vertical;
    uint32_t reserved[2];
} __attribute__((aligned(16)));
struct uhci_td {
    volatile uint32_t link, status, token, buffer;
    uint32_t reserved[3];
} __attribute__((aligned(16)));

static struct uhci_qh uhci_frames[USB_MAX_HC][1024] __attribute__((aligned(4096)));
static struct uhci_qh uhci_qhs[USB_MAX_HC] __attribute__((aligned(16)));
static struct uhci_td uhci_tds[USB_MAX_HC] __attribute__((aligned(16)));

static void uhci_reset(uint16_t io)
{
    outw(io + UHCI_INTR, 0);
    outw(io + UHCI_CMD, UHCI_CMD_HCRESET);
    for (uint32_t t = 0; t < USB_TIMEOUT_US / USB_DELAY_STEP; ++t) {
        if (!(inw(io + UHCI_CMD) & UHCI_CMD_HCRESET)) break;
        delay_us(USB_DELAY_STEP);
    }
    outw(io + UHCI_CMD, 0);
}

static void uhci_start(uint16_t io, uint32_t index)
{
    uhci_reset(io);
    struct uhci_qh* frame = uhci_frames[index];
    for (int i = 0; i < 1024; ++i) {
        frame[i].horizontal = TD_LINK_TERM;
        frame[i].vertical = 0;
    }
    uhci_qhs[index].horizontal = TD_LINK_TERM;
    uhci_qhs[index].vertical = TD_LINK_TERM;
    outl(io + UHCI_FLBASE, (uint32_t)(uintptr_t)frame);
    outw(io + UHCI_SOF, 0x40);
    outw(io + UHCI_FRNUM, 0);
    outw(io + UHCI_CMD, UHCI_CMD_RUN | UHCI_CMD_CF | UHCI_CMD_RW);
}

static int uhci_packet(uint32_t index, uint8_t addr, uint8_t ep, uint8_t pid,
                       uint8_t* data, uint32_t len, uint8_t toggle)
{
    if (len > 1024) return -1;
    struct uhci_qh* frame = uhci_frames[index];
    struct uhci_qh* qh = &uhci_qhs[index];
    struct uhci_td* td = &uhci_tds[index];
    uint32_t maxlen = len ? ((len - 1) & 0x7FFu) : 0x7FFu;

    td->link = TD_LINK_TERM;
    td->status = TD_ACTIVE;
    td->token = TD_TOKEN(pid, addr, ep, toggle, maxlen);
    td->buffer = (uint32_t)(uintptr_t)data;
    qh->vertical = (uint32_t)(uintptr_t)td;
    for (int i = 0; i < 1024; ++i)
        frame[i].horizontal = ((uint32_t)(uintptr_t)qh) | TD_LINK_QH;

    uint32_t waited = 0;
    while (waited < USB_TIMEOUT_US) {
        uint32_t status = td->status;
        if (!(status & TD_ACTIVE)) {
            if (status & ((1u << 22) | (1u << 17) | (1u << 18) |
                          (1u << 20) | (1u << 21))) {
                qh->vertical = TD_LINK_TERM;
                for (int i = 0; i < 1024; ++i) frame[i].horizontal = TD_LINK_TERM;
                return -1;
            }
            if (status & (1u << 19)) { // NAK — повторить
                td->status = TD_ACTIVE;
                td->token = TD_TOKEN(pid, addr, ep, toggle, maxlen);
            } else {
                qh->vertical = TD_LINK_TERM;
                for (int i = 0; i < 1024; ++i) frame[i].horizontal = TD_LINK_TERM;
                return (int)((status & 0x7FFu) + 1u);
            }
        }
        delay_us(USB_DELAY_STEP);
        waited += USB_DELAY_STEP;
    }
    qh->vertical = TD_LINK_TERM;
    for (int i = 0; i < 1024; ++i) frame[i].horizontal = TD_LINK_TERM;
    return -1;
}

static int uhci_port_present(uint16_t io, uint8_t port)
{
    uint16_t st = inw(io + UHCI_PORTSC0 + port * 2);
    return (st & UHCI_CCS) ? 1 : 0;
}
static void uhci_port_reset(uint16_t io, uint8_t port)
{
    uint16_t reg = UHCI_PORTSC0 + port * 2;
    uint16_t st = inw(io + reg);
    outw(io + reg, st | UHCI_RESET);
    delay_us(60000);
    outw(io + reg, (uint16_t)((st | UHCI_PED) & ~UHCI_RESET));
    delay_us(10000);
}

struct usb_device {
    uint8_t address, mps0;
    uint8_t in_ep, out_ep;
    uint16_t in_mps, out_mps;
    uint8_t in_toggle, out_toggle;
};
struct usb_hc {
    enum hc_type type;
    uint16_t io;
    uint8_t* mmio;
    uint8_t* op;
    uint32_t index;
    uint8_t port_count;
    struct usb_device device[USB_MAX_PORTS];
    uint8_t device_count;
};
// ---------- EHCI ----------
#define EHCI_CMD       0x00
#define EHCI_STS       0x04
#define EHCI_INTR      0x08
#define EHCI_FRINDEX   0x0C
#define EHCI_DSSEG     0x10
#define EHCI_PERIODIC  0x14
#define EHCI_ASYNC     0x18
#define EHCI_CONFIGFLAG 0x40
#define EHCI_PORTSC    0x44

#define EHCI_CMD_RUN       (1u << 0)
#define EHCI_CMD_HCRESET   (1u << 1)
#define EHCI_CMD_ASYNC     (1u << 5)
#define EHCI_STS_HALT      (1u << 12)
#define EHCI_STS_ASYNC     (1u << 15)
#define EHCI_PORT_CCS      (1u << 0)
#define EHCI_PORT_PE       (1u << 2)
#define EHCI_PORT_RESET    (1u << 8)

#define QTD_ACTIVE   (1u << 7)
#define QTD_HALT     (1u << 6)
#define QTD_ERRORS   (0x3Cu)      // bits 2..5
#define QTD_PID_OUT  0
#define QTD_PID_IN   1
#define QTD_PID_SETUP 2

struct ehci_qh {
    volatile uint32_t next, epchar, epcaps, current;
    volatile uint32_t next_qtd, altnext, token;
    volatile uint32_t buf[5];
    uint32_t pad[4];
} __attribute__((aligned(32)));

static struct ehci_qh ehci_qhs[USB_MAX_HC] __attribute__((aligned(32))) = { [0].next = 1 };
struct ehci_qtd {
    volatile uint32_t next, altnext, token;
    volatile uint32_t buf[5];
    uint32_t pad[4];
} __attribute__((aligned(32)));
static struct ehci_qtd ehci_qtds[USB_MAX_HC] __attribute__((aligned(32)));

static inline uint32_t ehci_read(uint8_t* mmio, uint32_t off)
{
    return *(volatile uint32_t*)(mmio + off);
}
static inline void ehci_write(uint8_t* mmio, uint32_t off, uint32_t v)
{
    *(volatile uint32_t*)(mmio + off) = v;
}

static void ehci_start(struct usb_hc* hc)
{
    uint8_t* mmio = hc->mmio;
    if (!mmio) return;
    hc->op = mmio + (mmio[0] ? mmio[0] : 0x20);
    mmio = hc->op;
    ehci_write(mmio, EHCI_CMD, EHCI_CMD_HCRESET);
    for (uint32_t t = 0; t < USB_TIMEOUT_US / USB_DELAY_STEP; ++t) {
        if (!(ehci_read(mmio, EHCI_CMD) & EHCI_CMD_HCRESET)) break;
        delay_us(USB_DELAY_STEP);
    }
    ehci_write(mmio, EHCI_CMD, 0);
    ehci_write(mmio, EHCI_INTR, 0);
    ehci_write(mmio, EHCI_ASYNC, 0);
    ehci_write(mmio, EHCI_PERIODIC, 0);
    ehci_write(mmio, EHCI_DSSEG, 0);
    ehci_write(mmio, EHCI_FRINDEX, 0);
    ehci_write(mmio, EHCI_CONFIGFLAG, 1); // ports -> EHCI
    ehci_write(mmio, EHCI_CMD, EHCI_CMD_RUN);
    uint32_t hcsparams = *(volatile uint32_t*)(hc->mmio + 0x04);
    uint32_t nports = hcsparams & 0x0Fu;   // HCSPARAMS.N_PORTS
    hc->port_count = (nports && nports <= USB_MAX_PORTS) ? (uint8_t)nports : 8;
}

static int ehci_port_present(struct usb_hc* hc, uint8_t port)
{
    uint32_t st = ehci_read(hc->op, EHCI_PORTSC + port * 4);
    return (st & EHCI_PORT_CCS) ? 1 : 0;
}
static void ehci_port_reset(struct usb_hc* hc, uint8_t port)
{
    uint8_t* mmio = hc->op;
    uint32_t off = EHCI_PORTSC + port * 4;
    uint32_t st = ehci_read(mmio, off);
    ehci_write(mmio, off, (st & ~(uint32_t)EHCI_PORT_PE) | EHCI_PORT_RESET);
    delay_us(60000);
    ehci_write(mmio, off, ehci_read(mmio, off) & ~(uint32_t)EHCI_PORT_RESET);
    delay_us(10000);
}

static int ehci_packet(struct usb_hc* hc, uint8_t addr, uint8_t ep,
                       uint8_t pid_usb, uint8_t* data, uint32_t len,
                       uint8_t toggle, uint16_t mps)
{
    if (len > 0x7FFF) return -1;
    uint8_t* mmio = hc->op;
    uint32_t index = hc->index;
    struct ehci_qh* qh = &ehci_qhs[index];
    uint32_t pid = (pid_usb == USB_PID_SETUP) ? QTD_PID_SETUP :
                   (pid_usb == USB_PID_IN) ? QTD_PID_IN : QTD_PID_OUT;

    // Async schedule must be stopped before the queue head is reprogrammed.
    ehci_write(mmio, EHCI_CMD, ehci_read(mmio, EHCI_CMD) & ~EHCI_CMD_ASYNC);
    for (uint32_t t = 0; t < USB_TIMEOUT_US / USB_DELAY_STEP; ++t) {
        if (!(ehci_read(mmio, EHCI_STS) & EHCI_STS_ASYNC)) break;
        delay_us(USB_DELAY_STEP);
    }
    // Give the controller time to rip its cached queue before reusing the QH.
    delay_us(20000);

    uint32_t qh_addr = (uint32_t)(uintptr_t)qh;
    qh->next = (qh_addr & ~0x1Fu) | 0x2u;       // QH -> itself, type QH
    qh->epchar = (0xFu << 28) |                  // NAK reload
                 ((uint32_t)((ep == 0) ? 64 : mps) << 16) |
                 (1u << 15) | (1u << 14) |       // head, toggle from qTD
                 (2u << 12) |                    // high speed
                 ((uint32_t)ep << 8) | addr;
    qh->epcaps = 1u << 30;                       // MULT = 1
    struct ehci_qtd* td = &ehci_qtds[index];
    uint32_t qtd_addr = (uint32_t)(uintptr_t)td;
    uint32_t token = ((uint32_t)toggle << 31) |
                     ((len & 0x7FFFu) << 16) | (3u << 10) | (pid << 8) |
                     QTD_ACTIVE;
    td->next = 1;                                // terminate
    td->altnext = 1;
    td->token = token;
    td->buf[0] = (uint32_t)(uintptr_t)data;
    for (int i = 1; i < 5; ++i) td->buf[i] = 0;
    for (int i = 0; i < 4; ++i) td->pad[i] = 0;

    qh->current = qtd_addr;                      // HC fetch-ет этот qTD
    qh->next_qtd = 1;
    qh->altnext = 1;
    qh->token = token;
    qh->buf[0] = td->buf[0];
    for (int i = 1; i < 5; ++i) qh->buf[i] = 0;

    ehci_write(mmio, EHCI_ASYNC, qh_addr & ~0x1Fu);
    ehci_write(mmio, EHCI_CMD, ehci_read(mmio, EHCI_CMD) |
                               EHCI_CMD_ASYNC | EHCI_CMD_RUN);

    uint32_t actual = 0;
    uint32_t waited = 0;
    while (waited < USB_TIMEOUT_US) {
        uint32_t token = td->token;
        if (!(token & QTD_ACTIVE)) {
            if (token & (QTD_HALT | QTD_ERRORS)) {
                ehci_write(mmio, EHCI_CMD,
                           ehci_read(mmio, EHCI_CMD) & ~EHCI_CMD_ASYNC);
                return -1;
            }
            actual = len - ((token >> 16) & 0x7FFFu);
            break;
        }
        delay_us(USB_DELAY_STEP);
        waited += USB_DELAY_STEP;
    }
    ehci_write(mmio, EHCI_CMD, ehci_read(mmio, EHCI_CMD) & ~EHCI_CMD_ASYNC);
    if (waited >= USB_TIMEOUT_US) {
        return -1;
    }
    return (int)actual;
}


// ---------- OHCI ----------
#define OHCI_CONTROL    0x04
#define OHCI_CMDSTATUS  0x08
#define OHCI_HCCA       0x18
#define OHCI_CTRL_HEAD  0x20
#define OHCI_BULK_HEAD  0x28
#define OHCI_FMINTERVAL 0x34
#define OHCI_RH_DESC_A  0x48
#define OHCI_RH_STATUS  0x50
#define OHCI_RH_PORT    0x54

#define OHCI_CLE        (1u << 4)
#define OHCI_BLE        (1u << 5)
#define OHCI_OPERATIONAL (2u << 6)
#define OHCI_PORT_CCS   (1u << 0)
#define OHCI_PORT_POWER (1u << 8)
#define OHCI_PORT_RESET (1u << 4)

#define OHCI_TD_DONE    (1u << 17)
#define OHCI_TD_R       (1u << 18)
#define OHCI_DP_SETUP   0u
#define OHCI_DP_OUT     1u
#define OHCI_DP_IN      2u
#define OHCI_TD_TOGGLE0 (2u << 24)
#define OHCI_TD_TOGGLE1 (3u << 24)
#define OHCI_DI_NONE    (7u << 21)
#define OHCI_TD_CC_SHIFT 28

struct ohci_ed {
    volatile uint32_t flags, tail, head, next;
} __attribute__((aligned(16)));
struct ohci_td {
    volatile uint32_t flags, cbp, next, be;
} __attribute__((aligned(16)));

static uint8_t ohci_hcca[256] __attribute__((aligned(256)));
static struct ohci_ed ohci_eds[USB_MAX_HC][16] __attribute__((aligned(16)));
static uint32_t ohci_ed_slot[USB_MAX_HC];
static struct ohci_td ohci_tds[USB_MAX_HC] __attribute__((aligned(16)));
static struct ohci_td ohci_dummy_tds[USB_MAX_HC] __attribute__((aligned(16)));

static void ohci_start(struct usb_hc* hc)
{
    uint8_t* mmio = hc->mmio;
    if (!mmio) return;
    *(volatile uint32_t*)(mmio + OHCI_CMDSTATUS) = 1; // HCR
    for (uint32_t t = 0; t < USB_TIMEOUT_US / USB_DELAY_STEP; ++t) {
        if (!(*(volatile uint32_t*)(mmio + OHCI_CMDSTATUS) & 1)) break;
        delay_us(USB_DELAY_STEP);
    }
    for (int i = 0; i < 256; ++i) ohci_hcca[i] = 0;
    *(volatile uint32_t*)(mmio + OHCI_HCCA) = (uint32_t)(uintptr_t)ohci_hcca;
    *(volatile uint32_t*)(mmio + OHCI_FMINTERVAL) = 0x2EDF;
    *(volatile uint32_t*)(mmio + OHCI_RH_DESC_A) = 0x60 | 2u; // 2 ports, power
    *(volatile uint32_t*)(mmio + OHCI_RH_STATUS) = 1u << 16; // hub power on
    for (int p = 0; p < 2; ++p)
        *(volatile uint32_t*)(mmio + OHCI_RH_PORT + p * 4) = OHCI_PORT_POWER;
    for (int i = 0; i < 16; ++i) ohci_eds[hc->index][i].next = 0;
    ohci_ed_slot[hc->index] = 0;
    *(volatile uint32_t*)(mmio + OHCI_CONTROL) =
        OHCI_OPERATIONAL | OHCI_CLE | OHCI_BLE;
    uint32_t nports = *(volatile uint32_t*)(mmio + OHCI_RH_DESC_A) & 0x0Fu;
    hc->port_count = (nports && nports <= USB_MAX_PORTS) ? (uint8_t)nports : 2;
}

static int ohci_port_present(struct usb_hc* hc, uint8_t port)
{
    uint8_t* mmio = hc->mmio;
    uint32_t st = *(volatile uint32_t*)(mmio + OHCI_RH_PORT + port * 4);
    return (st & OHCI_PORT_CCS) ? 1 : 0;
}
static void ohci_port_reset(struct usb_hc* hc, uint8_t port)
{
    uint8_t* mmio = hc->mmio;
    *(volatile uint32_t*)(mmio + OHCI_RH_PORT + port * 4) = OHCI_PORT_RESET;
    delay_us(60000);
    *(volatile uint32_t*)(mmio + OHCI_RH_PORT + port * 4) = 0;
    delay_us(10000);
}

static int ohci_packet(struct usb_hc* hc, uint8_t addr, uint8_t ep, uint8_t pid_usb,
                       uint8_t* data, uint32_t len, uint8_t toggle, uint16_t mps,
                       int control)
{
    if (len > 1024) return -1;
    uint8_t* mmio = hc->mmio;
    uint32_t slot = ohci_ed_slot[hc->index]++ % 16;
    struct ohci_ed* ed = &ohci_eds[hc->index][slot];
    struct ohci_td* td = &ohci_tds[hc->index];
    uint32_t dp = (pid_usb == USB_PID_SETUP) ? OHCI_DP_SETUP :
                  (pid_usb == USB_PID_IN) ? OHCI_DP_IN : OHCI_DP_OUT;
    uint32_t ed_addr = (uint32_t)(uintptr_t)ed;
    uint32_t td_addr = (uint32_t)(uintptr_t)td;
    uint32_t dummy_addr = (uint32_t)(uintptr_t)&ohci_dummy_tds[hc->index];

    ed->flags = addr | ((uint32_t)ep << 7) | (3u << 11) | ((uint32_t)mps << 16);
    // After the TD retires the HC follows td.next into the dummy TD;
    // head == tail then ends the queue (a zero next pointer would die).
    ed->tail = dummy_addr;
    ed->head = td_addr;
    ed->next = 0;

    td->flags = (toggle ? OHCI_TD_TOGGLE1 : OHCI_TD_TOGGLE0) |
                (dp << 19) | OHCI_DI_NONE | OHCI_TD_R;
    td->cbp = len ? (uint32_t)(uintptr_t)data : 1; // zero-length status TD
    td->next = dummy_addr;
    td->be = len ? (uint32_t)(uintptr_t)(data + len - 1) : 0;

    uint32_t head_reg = control ? OHCI_CTRL_HEAD : OHCI_BULK_HEAD;
    *(volatile uint32_t*)(mmio + head_reg) = 0;   // drop cached halted ED
    *(volatile uint32_t*)(mmio + head_reg) = ed_addr;
    // Control/Bulk List Filled:Without this the HC will not fetch the ED.
    *(volatile uint32_t*)(mmio + OHCI_CMDSTATUS) = control ? (1u << 1) : (1u << 2);

    uint32_t waited = 0;
    while (waited < USB_TIMEOUT_US) {
        uint32_t flags = td->flags;
        uint32_t cc = (flags >> OHCI_TD_CC_SHIFT) & 0xF;
        if (cc) return -1;
        // HC writes CBP=0 when the whole buffer was transferred.
        if (td->cbp == 0) return (int)len;
        // Short packet: CBP points to the first byte after the data.
        uint32_t base = (uint32_t)(uintptr_t)data;
        if (td->cbp > base && td->cbp <= base + len)
            return (int)(td->cbp - base);
        delay_us(USB_DELAY_STEP);
        waited += USB_DELAY_STEP;
    }
    return -1;
}

// ---------- generic controller interface ----------
static struct usb_hc hcs[USB_MAX_HC];
static uint32_t hc_count;

struct usb_lun {
    struct usb_hc* hc;
    struct usb_device* dev;
    uint8_t lun;
    uint32_t sectors;
    int online;
    blockdev_t block;
    char name[8];
};
static struct usb_lun luns[USB_MAX_LUNS];
static uint32_t lun_count;

static void hc_start(struct usb_hc* hc)
{
    if (hc->type == HC_UHCI) {
        uhci_start(hc->io, hc->index);
        hc->port_count = 2;
    } else if (hc->type == HC_OHCI) {
        ohci_start(hc);
    } else {
        ehci_start(hc);
    }
}
static int hc_port_present(struct usb_hc* hc, uint8_t port)
{
    if (hc->type == HC_UHCI) return uhci_port_present(hc->io, port);
    if (hc->type == HC_OHCI) return ohci_port_present(hc, port);
    return ehci_port_present(hc, port);
}
static void hc_port_reset(struct usb_hc* hc, uint8_t port)
{
    if (hc->type == HC_UHCI) uhci_port_reset(hc->io, port);
    else if (hc->type == HC_OHCI) ohci_port_reset(hc, port);
    else ehci_port_reset(hc, port);
}
static int hc_packet(struct usb_hc* hc, uint8_t addr, uint8_t ep, uint8_t pid,
                     uint8_t* data, uint32_t len, uint8_t toggle, uint16_t mps)
{
    if (hc->type == HC_UHCI)
        return uhci_packet(hc->index, addr, ep, pid, data, len, toggle);
    if (hc->type == HC_OHCI)
        return ohci_packet(hc, addr, ep, pid, data, len, toggle, mps, ep == 0);
    return ehci_packet(hc, addr, ep, pid, data, len, toggle, mps);
}

// ---------- control transfers ----------
static int usb_control(struct usb_hc* hc, uint8_t addr, uint8_t mps,
                       uint8_t request_type, uint8_t request, uint16_t value,
                       uint16_t index, uint16_t length, uint8_t* data)
{
    uint8_t setup[8] = {
        request_type, request,
        (uint8_t)value, (uint8_t)(value >> 8),
        (uint8_t)index, (uint8_t)(index >> 8),
        (uint8_t)length, (uint8_t)(length >> 8)
    };
    if (hc_packet(hc, addr, 0, USB_PID_SETUP, setup, 8, 0, mps) < 0) return -1;

    uint8_t toggle = 1;
    uint32_t done = 0;
    if (length) {
        uint8_t pid = (request_type & 0x80) ? USB_PID_IN : USB_PID_OUT;
        while (done < length) {
            uint32_t chunk = length - done;
            if (chunk > mps) chunk = mps;
            int n = hc_packet(hc, addr, 0, pid, data + done, chunk, toggle, mps);
            if (n < 0) return -1;
            if ((uint32_t)n < chunk) { done += (uint32_t)n; break; }
            done += chunk;
            toggle ^= 1;
        }
    }
    uint8_t status_pid = (request_type & 0x80) ? USB_PID_OUT : USB_PID_IN;
    if (hc_packet(hc, addr, 0, status_pid, 0, 0, 1, mps) < 0) return -1;
    return (int)done;
}
static int usb_get_desc(struct usb_hc* hc, uint8_t addr, uint8_t mps,
                        uint8_t type, uint8_t* buf, uint16_t len)
{
    return usb_control(hc, addr, mps, 0x80, USB_REQ_GET_DESC,
                       (uint16_t)(type << 8), 0, len, buf);
}

// ---------- enumeration ----------
static int usb_enumerate_port(struct usb_hc* hc, uint8_t port)
{
    if (!hc_port_present(hc, port)) return 0;
    hc_port_reset(hc, port);
    delay_us(50000);

    uint8_t desc[8];
    if (usb_get_desc(hc, 0, 8, USB_DT_DEVICE, desc, 8) != 8) return -1;
    uint8_t mps0 = desc[7];
    if (!mps0 || mps0 > 64) return -1;

    uint8_t address = (uint8_t)(port + 1);
    if (usb_control(hc, 0, mps0, 0x00, USB_REQ_SET_ADDRESS,
                    address, 0, 0, 0) < 0) return -1;
    delay_us(3000);

    uint8_t full_desc[18];
    if (usb_get_desc(hc, address, mps0, USB_DT_DEVICE, full_desc, 18) != 18)
        return -1;

    uint8_t cfg[192];
    int n = usb_get_desc(hc, address, mps0, USB_DT_CONFIG, cfg, 9);
    if (n != 9) return -1;
    uint16_t total = (uint16_t)(cfg[2] | (cfg[3] << 8));
    if (total > sizeof(cfg)) total = sizeof(cfg);
    if (usb_get_desc(hc, address, mps0, USB_DT_CONFIG, cfg, total) != total)
        return -1;
    if (usb_control(hc, address, mps0, 0x00, USB_REQ_SET_CONFIG,
                    1, 0, 0, 0) < 0) return -1;
    delay_us(10000);

    struct usb_device* dev = &hc->device[hc->device_count++];
    dev->address = address;
    dev->mps0 = mps0;
    dev->in_ep = dev->out_ep = 0;
    dev->in_mps = dev->out_mps = 0;
    dev->in_toggle = dev->out_toggle = 0;

    uint8_t* p = cfg;
    uint8_t* end = cfg + total;
    while (p + 2 <= end) {
        uint8_t len = p[0];
        if (!len || p + len > end) break;
        if (p[1] == 4 && len >= 9 && p[5] == USB_CLASS_MASS &&
            p[6] == 6 && p[7] == USB_PROTO_BOT) {
            uint8_t* q = p + len;
            while (q + 2 <= end) {
                uint8_t qlen = q[0];
                if (!qlen || q + qlen > end) break;
                if (q[1] == 5 && qlen >= 7 && (q[3] & 3) == 2) {
                    uint8_t ep = q[2] & 0x0F;
                    uint16_t mps = (uint16_t)(q[4] | (q[5] << 8));
                    if (q[2] & 0x80) {
                        dev->in_ep = ep; dev->in_mps = mps;
                    } else {
                        dev->out_ep = ep; dev->out_mps = mps;
                    }
                }
                q += qlen;
            }
        }
        p += len;
    }
    if (!dev->in_ep || !dev->out_ep || !dev->in_mps || !dev->out_mps) return -1;
    return 0;
}

// ---------- Bulk-Only Transport ----------
struct cbw {
    uint32_t signature, tag, data_len;
    uint8_t flags, lun, cb_len, cb[16];
} __attribute__((packed));
struct csw {
    uint32_t signature, tag, residue;
    uint8_t status;
} __attribute__((packed));

static int bulk_out(struct usb_hc* hc, struct usb_device* dev,
                    uint8_t* buf, uint32_t len)
{
    uint32_t done = 0;
    while (done < len) {
        uint32_t chunk = len - done;
        if (chunk > dev->out_mps) chunk = dev->out_mps;
        int n = hc_packet(hc, dev->address, dev->out_ep, USB_PID_OUT,
                          buf + done, chunk, dev->out_toggle, dev->out_mps);
        if (n < 0) return -1;
        dev->out_toggle ^= 1;
        done += chunk;
    }
    return (int)done;
}
static int bulk_in(struct usb_hc* hc, struct usb_device* dev,
                   uint8_t* buf, uint32_t len)
{
    uint32_t done = 0;
    while (done < len) {
        uint32_t chunk = len - done;
        if (chunk > dev->in_mps) chunk = dev->in_mps;
        int n = hc_packet(hc, dev->address, dev->in_ep, USB_PID_IN,
                          buf + done, chunk, dev->in_toggle, dev->in_mps);
        if (n < 0) return -1;
        dev->in_toggle ^= 1;
        if ((uint32_t)n < chunk) { done += (uint32_t)n; break; }
        done += chunk;
    }
    return (int)done;
}
static int bot_transfer(struct usb_hc* hc, struct usb_device* dev, uint8_t lun,
                        uint8_t* cdb, uint8_t cdb_len, uint8_t direction,
                        uint8_t* data, uint32_t data_len)
{
    static uint32_t tag = 1;
    struct cbw cbw;
    struct csw csw = { 0, 0, 0, 0 };
    uint8_t* bytes = (uint8_t*)&cbw;
    for (uint32_t i = 0; i < sizeof(cbw); ++i) bytes[i] = 0;
    cbw.signature = 0x43425355u;
    cbw.tag = tag++;
    cbw.data_len = data_len;
    cbw.flags = direction;
    cbw.lun = lun;
    cbw.cb_len = cdb_len;
    for (uint8_t i = 0; i < cdb_len; ++i) cbw.cb[i] = cdb[i];

    if (bulk_out(hc, dev, bytes, sizeof(cbw)) < 0) return -1;
    if (data_len) {
        if (direction & 0x80) {
            if (bulk_in(hc, dev, data, data_len) != (int)data_len) return -1;
        } else if (bulk_out(hc, dev, data, data_len) < 0) {
            return -1;
        }
    }
    if (bulk_in(hc, dev, (uint8_t*)&csw, sizeof(csw)) != (int)sizeof(csw)) return -1;
    if (csw.signature != 0x53425355u || csw.tag != cbw.tag) return -1;
    return csw.status == 0 ? 0 : -1;
}
static int bot_reset(struct usb_hc* hc, struct usb_device* dev)
{
    if (usb_control(hc, dev->address, dev->mps0, 0x21, USB_BOT_RESET,
                    0, 0, 0, 0) < 0) return -1;
    delay_us(50000);
    dev->in_toggle = dev->out_toggle = 0;
    return 0;
}
static uint8_t bot_get_max_lun(struct usb_hc* hc, struct usb_device* dev)
{
    uint8_t value = 0;
    if (usb_control(hc, dev->address, dev->mps0, 0xA1, USB_BOT_GET_MAX_LUN,
                    0, 0, 1, &value) < 0) return 0;
    return value > 15 ? 15 : value;
}

static int scsi_read_capacity(struct usb_hc* hc, struct usb_device* dev,
                              uint8_t lun, uint32_t* sectors,
                              uint32_t* block_size)
{
    uint8_t cdb[10] = { 0x25, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    uint8_t data[8];
    if (bot_transfer(hc, dev, lun, cdb, 10, 0x80, data, 8) != 0) return -1;
    *sectors = ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) |
               ((uint32_t)data[2] << 8) | data[3];
    *block_size = ((uint32_t)data[4] << 24) | ((uint32_t)data[5] << 16) |
                  ((uint32_t)data[6] << 8) | data[7];
    if (*block_size != 512 || *sectors == 0xFFFFFFFFu) return -1;
    ++*sectors;   // READ CAPACITY возвращает последний LBA
    return 0;
}
static uint8_t scsi_buffer[512 * 8];
static int scsi_rw(struct usb_hc* hc, struct usb_device* dev, uint8_t lun,
                   uint32_t lba, uint8_t count, void* buf, int write)
{
    if (!count || count > 8) return -1;
    uint32_t bytes = (uint32_t)count * 512;
    if (write) {
        for (uint32_t i = 0; i < bytes; ++i)
            scsi_buffer[i] = ((uint8_t*)buf)[i];
    }
    uint8_t cdb[10] = { 0 };
    cdb[0] = write ? 0x2A : 0x28;
    cdb[2] = (uint8_t)(lba >> 24);
    cdb[3] = (uint8_t)(lba >> 16);
    cdb[4] = (uint8_t)(lba >> 8);
    cdb[5] = (uint8_t)lba;
    cdb[7] = (uint8_t)(count >> 8);
    cdb[8] = (uint8_t)count;
    if (bot_transfer(hc, dev, lun, cdb, 10, write ? 0 : 0x80,
                     scsi_buffer, bytes) != 0) return -1;
    if (!write) {
        for (uint32_t i = 0; i < bytes; ++i)
            ((uint8_t*)buf)[i] = scsi_buffer[i];
    }
    return 0;
}

// ---------- blockdev_t ----------
static int usb_read(blockdev_t* b, uint32_t lba, uint8_t count, void* buf)
{
    struct usb_lun* lun = (struct usb_lun*)b->context;
    if (!lun->online || lba >= lun->sectors || count > lun->sectors - lba) return -1;
    return scsi_rw(lun->hc, lun->dev, lun->lun, lba, count, buf, 0);
}
static int usb_write(blockdev_t* b, uint32_t lba, uint8_t count, const void* buf)
{
    struct usb_lun* lun = (struct usb_lun*)b->context;
    if (!lun->online || lba >= lun->sectors || count > lun->sectors - lba) return -1;
    return scsi_rw(lun->hc, lun->dev, lun->lun, lba, count, (void*)buf, 1);
}

// ---------- public API ----------
void usb_init(void)
{
    hc_count = 0;
    lun_count = 0;
    for (uint32_t i = 0; i < USB_MAX_LUNS; ++i) {
        luns[i].block.read = usb_read;
        luns[i].block.write = usb_write;
        luns[i].block.sectors = 0;
        luns[i].block.context = &luns[i];
        luns[i].online = 0;
        luns[i].name[0] = 0;
    }

    for (uint32_t bus = 0; bus < 4 && hc_count < USB_MAX_HC; ++bus) {
        for (uint32_t slot = 0; slot < 32 && hc_count < USB_MAX_HC; ++slot) {
            uint32_t id = pci_read32((uint8_t)bus, (uint8_t)slot, 0, 0);
            if ((id & 0xFFFFu) == 0xFFFFu) continue;
            uint32_t cls = pci_read32((uint8_t)bus, (uint8_t)slot, 0, 8);
            if ((cls >> 24) != 0x0C || ((cls >> 16) & 0xFF) != 0x03) continue;
            uint8_t prog = (uint8_t)(cls >> 8);
            enum hc_type type;
            if (prog == 0x00) type = HC_UHCI;
            else if (prog == 0x10) type = HC_OHCI;
            else if (prog == 0x20) type = HC_EHCI;
            else continue;

            uint32_t bar = pci_read32((uint8_t)bus, (uint8_t)slot, 0, 0x10);
            if (type == HC_UHCI) {
                bar = pci_read32((uint8_t)bus, (uint8_t)slot, 0, 0x20) & 0xFFF0u;
                if (!bar) continue;
            } else {
                bar &= 0xFFFFFFF0u;
                if (!bar) continue;
            }
            pci_write32((uint8_t)bus, (uint8_t)slot, 0, 4,
                        pci_read32((uint8_t)bus, (uint8_t)slot, 0, 4) | 6u);

            struct usb_hc* hc = &hcs[hc_count];
            hc->type = type;
            hc->index = hc_count;
            hc->io = (type == HC_UHCI) ? (uint16_t)bar : 0;
            hc->mmio = (type == HC_UHCI) ? 0 : (uint8_t*)(uintptr_t)bar;
            hc->device_count = 0;
            hc_start(hc);
            ++hc_count;

            for (uint8_t port = 0; port < hc->port_count; ++port) {
                if (usb_enumerate_port(hc, port) != 0) continue;
                struct usb_device* dev = 0;
                for (uint8_t d = 0; d < hc->device_count; ++d) {
                    if (hc->device[d].address == (uint8_t)(port + 1)) {
                        dev = &hc->device[d];
                        break;
                    }
                }
                if (!dev || bot_reset(hc, dev) != 0) continue;
                uint8_t max_lun = bot_get_max_lun(hc, dev);
                for (uint8_t ulun = 0; ulun <= max_lun; ++ulun) {
                uint32_t sectors = 0, block_size = 0;
                if (scsi_read_capacity(hc, dev, ulun, &sectors, &block_size) != 0 ||
                    lun_count >= USB_MAX_LUNS) continue;

                struct usb_lun* lun = &luns[lun_count++];
                lun->hc = hc;
                lun->dev = dev;
                lun->lun = ulun;
                lun->sectors = sectors;
                lun->online = 1;
                lun->block.sectors = sectors;
                lun->block.context = lun;
                lun->name[0] = 'U'; lun->name[1] = 'S'; lun->name[2] = 'B';
                lun->name[3] = (char)('0' + lun_count - 1); lun->name[4] = 0;
                }
            }
        }
    }
}

uint32_t usb_lun_count(void) { return lun_count; }
blockdev_t* usb_blockdev(uint32_t index)
{
    return (index < lun_count && luns[index].online) ? &luns[index].block : 0;
}
const char* usb_lun_name(uint32_t index)
{
    return index < lun_count ? luns[index].name : "Unknown";
}
uint32_t usb_lun_sectors(uint32_t index)
{
    return index < lun_count ? luns[index].sectors : 0;
}

uint32_t usb_hc_count(void) { return hc_count; }
uint8_t usb_hc_type(uint32_t i) { return i < hc_count ? (uint8_t)hcs[i].type : 0; }
uint8_t usb_hc_port_count(uint32_t i)
{
    return i < hc_count ? hcs[i].port_count : 0;
}
uint8_t usb_hc_device_count(uint32_t i)
{
    return i < hc_count ? hcs[i].device_count : 0;
}
uint16_t usb_hc_port_status(uint32_t i, uint8_t port)
{
    if (i >= hc_count || port >= hcs[i].port_count) return 0;
    struct usb_hc* hc = &hcs[i];
    if (hc->type == HC_UHCI) return inw(hc->io + UHCI_PORTSC0 + port * 2);
    if (hc->type == HC_OHCI)
        return (uint16_t)*(volatile uint32_t*)(hc->mmio + OHCI_RH_PORT + port * 4);
    return (uint16_t)ehci_read(hc->op, EHCI_PORTSC + port * 4);
}
