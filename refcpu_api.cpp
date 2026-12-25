#include "include/api/refcpu_api.h"

#include "include/CSR.h"
#include "include/ref.h"
#ifdef ENABLE_SPIKE
#include "include/spike_ref.h"   // Ref_cpu owns a unique_ptr<SpikeRef>: the type must be complete where it is destroyed
#endif

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

constexpr const char *kInitImage = "/dev/null";

struct RefCpuContextImpl {
  Ref_cpu cpu;
  SimConfig cfg;
};

RefCpuState export_state(const Ref_cpu &cpu) {
  RefCpuState state{};
  std::memcpy(state.gpr, cpu.state.gpr, sizeof(state.gpr));
#if FP
  std::memcpy(state.fpr, cpu.state.fpr, sizeof(state.fpr));
  state.fcsr = (static_cast<uint32_t>(cpu.fcsr_frm & 7u) << 5) | (cpu.fcsr_fflags & 0x1Fu);
#endif
  std::memcpy(state.csr, cpu.state.csr, sizeof(state.csr));
  state.csr[csr_mip] = cpu.visible_mip();
  state.csr[csr_sip] = cpu.visible_sip();
  state.pc = cpu.state.pc;
  state.store_addr = cpu.state.store_addr;
  state.store_data = cpu.state.store_data;
  state.store_strb = cpu.state.store_strb;
  state.store = cpu.state.store;
  state.instruction = cpu.Instruction;
  state.page_fault_inst = cpu.page_fault_inst;
  state.page_fault_load = cpu.page_fault_load;
  state.page_fault_store = cpu.page_fault_store;
  state.inst_idx = 0;
  state.commit_pc = 0;
  state.reserve_valid = cpu.state.reserve_valid;
  state.reserve_addr = cpu.state.reserve_addr;
  state.privilege = cpu.privilege;
  std::memcpy(state.ext_csr, cpu.ext_csr, sizeof(state.ext_csr));
  return state;
}

void import_state(Ref_cpu &cpu, const RefCpuState &state) {
  std::memcpy(cpu.state.gpr, state.gpr, sizeof(cpu.state.gpr));
#if FP
  std::memcpy(cpu.state.fpr, state.fpr, sizeof(cpu.state.fpr));
  cpu.fcsr_fflags = static_cast<uint8_t>(state.fcsr & 0x1Fu);
  cpu.fcsr_frm = static_cast<uint8_t>((state.fcsr >> 5) & 7u);
#endif
  std::memcpy(cpu.state.csr, state.csr, sizeof(cpu.state.csr));
  cpu.state.pc = state.pc;
  cpu.state.store_addr = state.store_addr;
  cpu.state.store_data = state.store_data;
  cpu.state.store_strb = state.store_strb;
  cpu.state.store = state.store;
  cpu.state.reserve_valid = state.reserve_valid;
  cpu.state.reserve_addr = state.reserve_addr;
  cpu.Instruction = state.instruction;
  cpu.page_fault_inst = state.page_fault_inst;
  cpu.page_fault_load = state.page_fault_load;
  cpu.page_fault_store = state.page_fault_store;
  cpu.privilege = state.privilege;
  std::memcpy(cpu.ext_csr, state.ext_csr, sizeof(cpu.ext_csr));
}

} // namespace

struct RefCpuContext : RefCpuContextImpl {};

RefCpuContext *refcpu_init(uint32_t reset_pc, uint32_t ram_size_bytes) {
  auto *ctx = new RefCpuContext();
  ctx->cfg.mode = SimMode::NORMAL;
  ctx->cfg.image_file = kInitImage;
  ctx->cfg.ram_size = ram_size_bytes;
  ctx->cpu.init(reset_pc, kInitImage, ram_size_bytes);
  ctx->cpu.sim_end = false;
  ctx->cpu.device_effects_enable = false;
  ctx->cpu.interrupt_delivery_enable = false;
  ctx->cpu.ref_only = true;
  ctx->cpu.uart_print = false;
  return ctx;
}

void refcpu_destroy(RefCpuContext *ctx) {
  delete ctx;
}

void refcpu_load_flash_image(RefCpuContext *ctx, const char *path) {
  if (ctx == nullptr || path == nullptr || path[0] == '\0') {
    return;
  }
  ctx->cpu.load_flash_image(path);
}

void refcpu_load_sdcard_image(RefCpuContext *ctx, const char *path) {
  if (ctx == nullptr || path == nullptr || path[0] == '\0') {
    return;
  }
  ctx->cpu.load_sdcard_image(path);
}

void refcpu_get_state(const RefCpuContext *ctx, RefCpuState *state) {
  if (ctx == nullptr || state == nullptr) {
    return;
  }
  *state = export_state(ctx->cpu);
}

void refcpu_set_state(RefCpuContext *ctx, const RefCpuState *state) {
  if (ctx == nullptr || state == nullptr) {
    return;
  }
  import_state(ctx->cpu, *state);
  ctx->cpu.external_csr_read = {};
}

const refcpu_xlen_t *refcpu_gpr(const RefCpuContext *ctx) { return ctx->cpu.state.gpr; }
#if FP
const uint64_t *refcpu_fpr(const RefCpuContext *ctx) { return ctx->cpu.state.fpr; }
uint32_t refcpu_fcsr(const RefCpuContext *ctx) {
  return (static_cast<uint32_t>(ctx->cpu.fcsr_frm & 7u) << 5) | (ctx->cpu.fcsr_fflags & 0x1Fu);
}
#endif
refcpu_xlen_t refcpu_csr(const RefCpuContext *ctx, int idx) {
  if (idx == csr_mip) return ctx->cpu.visible_mip();
  if (idx == csr_sip) return ctx->cpu.visible_sip();
  if (idx >= kBaseCsrNum && idx < kTotalCsrNum) return ctx->cpu.ext_csr[idx - kBaseCsrNum];
  return ctx->cpu.state.csr[idx];
}
void refcpu_set_ext_csr(RefCpuContext *ctx, int ext_idx, refcpu_xlen_t value) {
  if (ctx != nullptr && ext_idx >= 0 && ext_idx < kExtCsrNum) {
    ctx->cpu.ext_csr[ext_idx] = value;
  }
}
refcpu_xlen_t refcpu_pc(const RefCpuContext *ctx) { return ctx->cpu.state.pc; }
uint8_t refcpu_privilege(const RefCpuContext *ctx) { return ctx->cpu.privilege; }
void refcpu_reservation(const RefCpuContext *ctx, bool *valid, uint32_t *addr) {
  *valid = ctx->cpu.state.reserve_valid;
  *addr = ctx->cpu.state.reserve_addr;
}
void refcpu_store_info(const RefCpuContext *ctx, bool *store, uint32_t *addr) {
  *store = ctx->cpu.state.store;
  *addr = ctx->cpu.state.store_addr;
}
void refcpu_set_pc(RefCpuContext *ctx, refcpu_xlen_t pc) {
  // what import_state(export_state()) changes besides pc: the visible mip / sip into the CSR file
  const refcpu_xlen_t mip = ctx->cpu.visible_mip(), sip = ctx->cpu.visible_sip();
  ctx->cpu.state.csr[csr_mip] = mip;
  ctx->cpu.state.csr[csr_sip] = sip;
  ctx->cpu.state.pc = pc;
  ctx->cpu.external_csr_read = {};
}

void refcpu_get_step_info(const RefCpuContext *ctx, RefCpuStepInfo *info) {
  if (ctx == nullptr || info == nullptr) {
    return;
  }
  info->instruction = ctx->cpu.Instruction;
  info->inst_len = ctx->cpu.ilen;
  info->page_fault_inst = ctx->cpu.page_fault_inst;
  info->page_fault_load = ctx->cpu.page_fault_load;
  info->page_fault_store = ctx->cpu.page_fault_store;
  info->sim_end = ctx->cpu.sim_end;
  info->is_exception = ctx->cpu.is_exception;
  info->is_csr = ctx->cpu.is_csr;
  info->is_br = ctx->cpu.is_br;
  info->br_taken = ctx->cpu.br_taken;
  info->is_io = ctx->cpu.is_io;
}

void refcpu_step(RefCpuContext *ctx, uint64_t steps) {
  if (ctx == nullptr) {
    return;
  }
  for (uint64_t i = 0; i < steps; ++i) {
    if (ctx->cpu.sim_end) {
      break;
    }
    ctx->cpu.RISCV();
  }
}

namespace {
// memcpy that writes only the 4 KiB pages that differ: copying a mostly-zero 2 GiB image into a fresh calloc'ed one does not
// make the zero pages resident (same result as memcpy).
void copy_changed_pages(void *dst, const void *src, size_t bytes) {
  constexpr size_t kPage = 4096;
  auto *d = static_cast<uint8_t *>(dst);
  const auto *s = static_cast<const uint8_t *>(src);
  for (size_t off = 0; off < bytes; off += kPage) {
    const size_t n = bytes - off < kPage ? bytes - off : kPage;
    if (std::memcmp(d + off, s + off, n) != 0) std::memcpy(d + off, s + off, n);
  }
}
}  // namespace

void refcpu_sync_ram_from_dut(RefCpuContext *ctx, const uint32_t *ram_src,
                              size_t size_bytes) {
  if (ctx == nullptr || ram_src == nullptr || ctx->cpu.memory == nullptr) {
    return;
  }
  const size_t limit = static_cast<size_t>(ctx->cpu.ram_size);
  const size_t bytes = std::min(size_bytes, limit);
  copy_changed_pages(ctx->cpu.memory, ram_src, bytes);
  ctx->cpu.tlb_flush();
}

void refcpu_sync_sdram_from_dut(RefCpuContext *ctx,
                                const uint32_t *sdram_src,
                                size_t size_bytes) {
  if (ctx == nullptr || sdram_src == nullptr ||
      ctx->cpu.sdram_memory == nullptr) {
    return;
  }
  const size_t bytes = std::min(size_bytes, static_cast<size_t>(SDRAM_SIZE));
  copy_changed_pages(ctx->cpu.sdram_memory, sdram_src, bytes);
  ctx->cpu.tlb_flush();
}

uint64_t refcpu_restore_checkpoint(RefCpuContext *ctx, const char *path, bool mem_only, RefCpuState *restored) {
  const uint64_t interval = ctx->cpu.restore_checkpoint(path, mem_only);
  if (restored != nullptr && !mem_only) {
    *restored = export_state(ctx->cpu);
    restored->csr[csr_mip] = ctx->cpu.state.csr[csr_mip];
    restored->csr[csr_sip] = ctx->cpu.state.csr[csr_sip];
  }
  return interval;
}

uint32_t *refcpu_get_ram_ptr(RefCpuContext *ctx) {
  if (ctx != nullptr) ctx->cpu.tlb_flush();  // the caller may write through the pointer
  return ctx == nullptr ? nullptr : ctx->cpu.memory;
}

uint32_t *refcpu_get_sdram_ptr(RefCpuContext *ctx) {
  if (ctx != nullptr) ctx->cpu.tlb_flush();  // the caller may write through the pointer
  return ctx == nullptr ? nullptr : ctx->cpu.sdram_memory;
}

uint32_t refcpu_load_word(const RefCpuContext *ctx, uint32_t addr) {
  return ctx == nullptr ? 0u : ctx->cpu.load_word(addr);
}

void refcpu_store_word(RefCpuContext *ctx, uint32_t addr, uint32_t data) {
  if (ctx == nullptr) {
    return;
  }
  ctx->cpu.store_word(addr, data);
}

void refcpu_clear_io_words(RefCpuContext *ctx) {
  if (ctx == nullptr) {
    return;
  }
  ctx->cpu.io_words.clear();
}

void refcpu_set_io_word(RefCpuContext *ctx, uint32_t addr, uint32_t data) {
  if (ctx == nullptr) {
    return;
  }
  ctx->cpu.checkpoint_mmio_write_backing(addr, data);
}

uint32_t refcpu_get_io_word(const RefCpuContext *ctx, uint32_t addr) {
  return ctx == nullptr ? 0u : ctx->cpu.checkpoint_mmio_read_word(addr);
}

uint32_t refcpu_get_io_backing_word(const RefCpuContext *ctx, uint32_t addr) {
  if (ctx == nullptr) return 0u;
  const auto it = ctx->cpu.io_words.find(addr & ~0x3u);
  return it == ctx->cpu.io_words.end() ? 0u : it->second;
}

void refcpu_sync_mmio_devices_from_backing(RefCpuContext *ctx) {
  if (ctx == nullptr) {
    return;
  }
  ctx->cpu.checkpoint_mmio_sync_devices();
}

void refcpu_set_uart_print(RefCpuContext *ctx, bool enable) {
  if (ctx == nullptr) {
    return;
  }
  ctx->cpu.uart_print = enable;
}

void refcpu_set_ref_only(RefCpuContext *ctx, bool enable) {
  if (ctx == nullptr) {
    return;
  }
  ctx->cpu.ref_only = enable;
}

void refcpu_set_device_effects(RefCpuContext *ctx, bool enable) {
  if (ctx == nullptr) {
    return;
  }
  ctx->cpu.device_effects_enable = enable;
}

void refcpu_set_interrupt_delivery(RefCpuContext *ctx, bool enable) {
  if (ctx == nullptr) {
    return;
  }
  ctx->cpu.interrupt_delivery_enable = enable;
}

void refcpu_set_ebreak_trap(RefCpuContext *ctx, bool enable) {
  if (ctx == nullptr) {
    return;
  }
  ctx->cpu.ebreak_trap = enable;
}

void refcpu_set_next_csr_read(RefCpuContext *ctx, uint32_t csr_addr,
                              refcpu_xlen_t value) {
  if (ctx == nullptr) {
    return;
  }
  ctx->cpu.external_csr_read = {true, csr_addr, value};
}

bool refcpu_take_forced_interrupt(RefCpuContext *ctx, refcpu_xlen_t cause,
                                  uint8_t target_privilege,
                                  uint32_t pending_snapshot) {
  return ctx != nullptr && ctx->cpu.take_forced_interrupt(
                               cause, target_privilege, pending_snapshot);
}

void refcpu_force_next_page_fault(RefCpuContext *ctx, uint32_t type) {
  if (ctx == nullptr) return;
  ctx->cpu.force_pf_type = int(type);
  ++ctx->cpu.tlb_epoch;  // the inline TLB probe of loads / stores must miss so that va2pa() sees the forced fault
}

void refcpu_set_sim_end(RefCpuContext *ctx, bool value) {
  if (ctx == nullptr) {
    return;
  }
  ctx->cpu.sim_end = value;
}

void refcpu_set_sim_time(RefCpuContext *ctx, uint64_t sim_time) {
  if (ctx == nullptr) {
    return;
  }
  ctx->cpu.sim_time = sim_time;
}

bool refcpu_probe_pc_translation(RefCpuContext *ctx) {
  if (ctx == nullptr) {
    return false;
  }
  if (!satp_enabled(ctx->cpu.state.csr[csr_satp]) ||
      ctx->cpu.privilege == RISCV_MODE_M) {
    return true;
  }
  uint32_t p_addr = 0;
  return ctx->cpu.va2pa(p_addr, ctx->cpu.state.pc, 0);
}

// Data-side translation probe (no side effects): same decision as the load/store paths
// in exec.cpp (and the fetch path for type 0). type: 0 = fetch, 1 = load, 2 = store. Returns false on a page fault.
bool refcpu_translate_data(RefCpuContext *ctx, refcpu_xlen_t v_addr, uint32_t type,
                           uint32_t *p_addr) {
  // untranslated: identity, but an address above the 32-bit physical space must not alias into RAM: report an address
  // outside every region (0x7fffffff: between SDRAM and DDR)
  uint32_t p = ((v_addr >> 32) != 0) ? 0x7fffffffu : static_cast<uint32_t>(v_addr);
  bool ok = true;
  if (ctx != nullptr) {
    const uint32_t mstatus = ctx->cpu.state.csr[csr_mstatus];
    const uint32_t eff_priv =
        (type != 0 && ctx->cpu.privilege == RISCV_MODE_M &&
         (mstatus & MSTATUS_MPRV))
            ? GET_MPP(mstatus)
            : ctx->cpu.privilege;
    if (satp_enabled(ctx->cpu.state.csr[csr_satp]) && eff_priv != RISCV_MODE_M) {
      ok = ctx->cpu.va2pa(p, v_addr, type);
    }
  }
  if (p_addr != nullptr) {
    *p_addr = p;
  }
  return ok;
}
