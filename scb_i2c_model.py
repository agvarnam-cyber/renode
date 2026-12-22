# scb_i2c_model.py - Infineon SCB I2C master model for Renode (the logic)
#
# The SCB register front-end is the scb0 memory region in hello.repl; this
# module implements the register semantics and is imported by BOTH hook
# scripts (scb_write_hook.py / scb_read_hook.py). All Renode Python engines
# share one IronPython ScriptEngine, so the imported module object - and the
# STATE dictionary in it - is shared between the read-side and write-side
# hook scopes.
#
# Register semantics follow Infineon's SCB IP as published in cyip_scb.h
# (the Serial Communications Block shared by PSoC 6 and Traveo II, e.g.
# CYT3DL). Modeled subset - I2C master, 7-bit addressing, polling:
#
#   SCB_CTRL          0x000  MODE[25:24] (1 = I2C), ENABLED[31]
#   SCB_I2C_CTRL      0x060  MASTER_MODE[31]
#   SCB_I2C_STATUS    0x064  BUS_BUSY[0], M_READ[5]
#   SCB_I2C_M_CMD     0x068  M_START[0], M_ACK[2], M_NACK[3], M_STOP[4]
#   SCB_TX_FIFO_CTRL  0x204  TRIGGER_LEVEL[7:0], CLEAR[16]
#   SCB_TX_FIFO_STATUS 0x208 USED[8:0]
#   SCB_TX_FIFO_WR    0x240  DATA[7:0]
#   SCB_RX_FIFO_CTRL  0x304  TRIGGER_LEVEL[7:0], CLEAR[16]
#   SCB_RX_FIFO_STATUS 0x308 USED[8:0]
#   SCB_RX_FIFO_RD    0x340  DATA[7:0] (pops)
#   SCB_INTR_M        0xF00  I2C_NACK[1], I2C_ACK[2], I2C_STOP[4] (w1c)
#   SCB_INTR_M_SET    0xF04  software set of the INTR_M bits
#   SCB_INTR_M_MASK   0xF08 / _MASKED 0xF0C
#   SCB_INTR_TX       0xF80  TRIGGER[0] NOT_FULL[1] EMPTY[4] OVERFLOW[5] UNDERFLOW[6]
#   SCB_INTR_RX       0xFC0  TRIGGER[0] NOT_EMPTY[2] FULL[3] OVERFLOW[5] UNDERFLOW[6]
#   SCB_INTR_CAUSE    0xE00  M[0], TX[2], RX[3]
#
# Bus behavior (transaction level - the same choice Renode's own
# STM32F1_I2C model makes): bytes written after M_START are delivered to
# the slave as ONE transaction at M_STOP. For reads, the model pulls ALL
# available response bytes into the RX FIFO at M_START - like real
# hardware clocking bytes in while the transfer is open - from its own
# response queue (a known byte count; Renode's DummyI2CSlave pads reads
# with zeros, so its queue length cannot be observed and a read-ahead
# there would lose one real byte per transfer). Prime the queue from the
# Monitor with the `prime` command (defined in hello_i2c.resc):
#   (machine-0) prime 0x77 0x88
# Bytes the driver does not read before an RX FIFO CLEAR are discarded -
# exactly like clearing a hardware FIFO after a receive.
# Like real SCB, M_START/M_STOP do NOT clear the FIFOs - data persists
# and the driver owns FIFO_CTRL.CLEAR. Documented simplifications:
# M_ACK/M_NACK without M_STOP are ignored, the mock slave never
# clock-stretches, and arbitration loss / bus timeouts are not modeled.

FIFO_DEPTH = 128       # SCB FIFO size, CYT3DL-family; adjust per device
SLAVE_ADDR = 0x40      # the only attached slave on i2c0 (Mocks.DummyI2CSlave @ 0x40)

STATE = None

def init(machine):
    # idempotent: whichever side runs first (or the .resc) initializes
    global STATE
    if STATE is not None:
        return
    STATE = {
        'txq': [], 'rxq': [], 'regs': {},
        'rx_source': [],  # read data waiting to be clocked in (prime it!)
        'intr_m': 0, 'intr_tx_ev': 0, 'intr_rx_ev': 0,
        'bus_busy': 0, 'm_read': 0, 'tx_trig': 0, 'rx_trig': 0,
        'tx_state': 0, 'cur_addr': 0, 'cur_rwn': 0,
        'dummy': machine['sysbus.i2c0.i2cdummy'],
    }
    machine['sysbus.scb0'].Log(LogLevel.Info, 'SCB I2C model ready: slave 0x%02X at sysbus.i2c0, FIFO depth %d' % (SLAVE_ADDR, FIFO_DEPTH))

def prime(*bytes):
    # enqueue response bytes the mock deserializer will return on reads
    if STATE is None:
        raise Exception('scb_i2c_model not initialized yet')
    for b in bytes:
        STATE['rx_source'].append(int(b) & 0xFF)
    print 'SCB I2C: primed %d byte(s): %s' % (len(bytes), ' '.join('%02X' % (int(b) & 0xFF) for b in bytes))

def _intr_tx_level():
    used = len(STATE['txq'])
    v = STATE['intr_tx_ev']
    if used <= STATE['tx_trig']:
        v |= 0x1                                        # TRIGGER
    if used < FIFO_DEPTH:
        v |= 0x2                                        # NOT_FULL
    if used == 0:
        v |= 0x10                                       # EMPTY
    return v

def _intr_rx_level():
    used = len(STATE['rxq'])
    v = STATE['intr_rx_ev']
    if used >= STATE['rx_trig']:
        v |= 0x1                                        # TRIGGER
    if used > 0:
        v |= 0x4                                        # NOT_EMPTY
    if used >= FIFO_DEPTH:
        v |= 0x8                                        # FULL
    return v

def handle_write(machine, self, offset, value):
    init(machine)
    s = STATE
    o = offset
    v = value

    if o == 0x068:                                      # SCB_I2C_M_CMD
        if v & 0x1:                                     # M_START
            # per the SCB/PDL flow the first TX byte is the address byte
            # (addr<<1 | R/W), pushed to the TX FIFO before M_START
            addr_byte = s['txq'].pop(0) if s['txq'] else 0x00
            s['cur_addr'] = (addr_byte >> 1) & 0x7F
            s['cur_rwn'] = addr_byte & 1
            s['m_read'] = addr_byte & 1
            s['bus_busy'] = 1
            s['tx_state'] = 1
            if s['cur_addr'] == SLAVE_ADDR:
                s['intr_m'] |= 0x4                      # I2C_ACK
                self.Log(LogLevel.Info, 'SCB I2C: START %s slave 0x%02X' % ('read from' if s['cur_rwn'] else 'write to', s['cur_addr']))
                if s['cur_rwn']:
                    # hardware clocks response bytes into the RX FIFO while
                    # the transfer is open: pull everything that is primed,
                    # up to the FIFO depth
                    while s['rx_source'] and len(s['rxq']) < FIFO_DEPTH:
                        s['rxq'].append(s['rx_source'].pop(0))
            else:
                s['intr_m'] |= 0x2                       # I2C_NACK - no slave attached
                self.Log(LogLevel.Warning, 'SCB I2C: START to unattached slave 0x%02X -> NACK' % s['cur_addr'])
        if v & 0x10:                                    # M_STOP
            if s['tx_state'] == 1:
                if s['cur_addr'] == SLAVE_ADDR:
                    if not s['cur_rwn']:
                        if s['txq']:
                            self.Log(LogLevel.Info, 'SCB I2C: STOP, wrote [%s] to slave 0x%02X' % (' '.join('%02X' % b for b in s['txq']), s['cur_addr']))
                            from System import Array, Byte
                            s['dummy'].Write(Array[Byte](s['txq']))
                        s['txq'] = []
                    else:
                        s['txq'] = []
                    s['dummy'].FinishTransmission()
                else:
                    s['txq'] = []                       # NACKed write vanishes
                s['intr_m'] |= 0x10                      # I2C_STOP
                s['bus_busy'] = 0
                s['tx_state'] = 0
                s['m_read'] = 0
        # M_ACK / M_NACK without M_STOP: ignored (documented simplification)

    elif o == 0x240:                                    # SCB_TX_FIFO_WR
        if len(s['txq']) < FIFO_DEPTH:
            s['txq'].append(v & 0xFF)
        else:
            s['intr_tx_ev'] |= 0x20                     # OVERFLOW

    elif o == 0x204:                                    # SCB_TX_FIFO_CTRL
        s['regs'][0x204] = v
        s['tx_trig'] = v & 0xFF
        if v & 0x10000:                                 # CLEAR
            s['txq'] = []

    elif o == 0x304:                                    # SCB_RX_FIFO_CTRL
        s['regs'][0x304] = v
        s['rx_trig'] = v & 0xFF
        if v & 0x10000:                                 # CLEAR
            s['rxq'] = []

    elif o == 0xF00:                                    # SCB_INTR_M (w1c)
        s['intr_m'] &= (~v) & 0xFFFFFFFF

    elif o == 0xF04:                                    # SCB_INTR_M_SET
        s['intr_m'] |= v

    elif o == 0xF80:                                    # SCB_INTR_TX (w1c events)
        s['intr_tx_ev'] &= (~v) & 0xFFFFFFFF

    elif o == 0xFC0:                                    # SCB_INTR_RX (w1c events)
        s['intr_rx_ev'] &= (~v) & 0xFFFFFFFF

    else:
        # plain store for read-back: CTRL, I2C_CTRL, I2C_CFG, masks, ...
        s['regs'][o] = v

    return v  # the write itself proceeds to the backing memory unchanged

def handle_read(machine, self, offset, value):
    init(machine)
    s = STATE
    o = offset

    if o == 0x064:                                      # SCB_I2C_STATUS
        return (s['bus_busy'] & 0x1) | ((s['m_read'] & 0x1) << 5)

    if o == 0x208:                                      # SCB_TX_FIFO_STATUS
        return len(s['txq'])

    if o == 0x308:                                      # SCB_RX_FIFO_STATUS
        return len(s['rxq'])

    if o == 0x340:                                      # SCB_RX_FIFO_RD - pops!
        if s['rxq']:
            value = s['rxq'].pop(0)
        else:
            value = 0
            s['intr_rx_ev'] |= 0x40                     # UNDERFLOW (empty FIFO read)
        return value

    if o == 0xF00:                                      # SCB_INTR_M
        return s['intr_m']

    if o == 0xF0C:                                      # SCB_INTR_M_MASKED
        return s['intr_m'] & s['regs'].get(0xF08, 0)

    if o == 0xF80:                                      # SCB_INTR_TX
        return _intr_tx_level()

    if o == 0xF8C:                                      # SCB_INTR_TX_MASKED
        return _intr_tx_level() & s['regs'].get(0xF88, 0)

    if o == 0xFC0:                                      # SCB_INTR_RX
        return _intr_rx_level()

    if o == 0xFCC:                                      # SCB_INTR_RX_MASKED
        return _intr_rx_level() & s['regs'].get(0xFC8, 0)

    if o == 0xE00:                                      # SCB_INTR_CAUSE
        v = 0
        if s['intr_m'] & s['regs'].get(0xF08, 0):
            v |= 0x1                                    # M
        if _intr_tx_level() & s['regs'].get(0xF88, 0):
            v |= 0x4                                    # TX
        if _intr_rx_level() & s['regs'].get(0xFC8, 0):
            v |= 0x8                                    # RX
        return v

    if o in s['regs']:                                  # CTRL, I2C_CTRL, I2C_CFG, masks
        return s['regs'][o]

    return value  # untouched offset: keep what the backing memory returned

# Self-registration: this file is pulled in with `include @scb_i2c_model.py`
# (which executes it in the Monitor scope - the @-path machinery finds it,
# no sys.path games needed). Register the freshly created namespace as the
# 'scb_i2c_model' module so the hook scripts can `import scb_i2c_model` and
# share this state: all Renode Python engines use one ScriptEngine, so
# sys.modules is global. The functions defined above keep references to
# THIS scope's STATE, so read-side and write-side hooks mutate one model.
import sys as _sys
import types as _types
_m = _types.ModuleType('scb_i2c_model')
_m.__dict__.update(dict((k, v) for k, v in globals().items() if not k.startswith('_')))
_sys.modules['scb_i2c_model'] = _m
