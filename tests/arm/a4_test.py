"""LibTomMath resource contracts on the ARM calculator before and after A4."""
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0 as R0, UC_ARM_REG_R1 as R1, UC_ARM_REG_LR as LR, UC_ARM_REG_PC as PC


def has_leases(c):
    return 'hp39_digit_lease' in c.sym


def skip_lease(u, *unused):
    """Model all slots busy for a borrow only. Never skip release/resize."""
    if not u.reg_read(R0):
        assert u.reg_read(R1) in (32, 64)
        u.reg_write(PC, u.reg_read(LR))


def observe_limbs(c, callback, initial, grow):
    """Count logical allocations, including leases, not no-op mp_grow calls."""
    def visit(u, pc, size, name):
        if name == 'mp_grow' and c.read32(u.reg_read(R0)+4) >= u.reg_read(R1):
            return
        callback(u, pc, size, grow if name in ('mp_grow','realloc') else initial)
    for name in (('mp_init','mp_init_size','mp_grow') if has_leases(c) else ('calloc','realloc')):
        addr = c.sym[name] & ~1
        c.u.hook_add(UC_HOOK_CODE, visit, name, begin=addr, end=addr)


def refuse(c, key, initial, grow):
    u = c.u
    mp = has_leases(c) and key in (initial, grow)
    if mp and key == initial:
        # Both bn_mp_init and bn_mp_init_size store a null dp before MP_MEM.
        u.mem_write(u.reg_read(R0)+12, bytes(4))
    u.reg_write(R0, 0xfffffffe if mp else 0)
    u.reg_write(PC, u.reg_read(LR))


def busy_slots(c):
    """Use for legacy tests of physical heap calls; restore native order with hook_del."""
    pc = c.sym['hp39_digit_lease'] & ~1
    return c.u.hook_add(UC_HOOK_CODE, skip_lease, begin=pc, end=pc)
