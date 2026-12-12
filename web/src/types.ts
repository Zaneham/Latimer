/**
 * @file Domain types for Latimer's guests, Lingua IR, host backends, runner, and diagnostics.
 * @module types
 */

/** Supported guest instruction set architectures in Latimer. */
export type GuestIsa = 'ptx' | 'sass' | 'gcn' | 'ttx';

/** Supported guest input modes in the workbench editor/inspector. */
export type GuestInputMode = 'auto' | 'ptx' | 'sass-asm' | 'gcn-asm' | 'ttx-hex';

/** Supported host backend identifiers emitted from Lingua IR. */
export type HostBackendId =
  | 'x86-64'
  | 'aarch64'
  | 'rv64'
  | 'z'
  | 'spv'
  | 'amd'
  | 'nv'
  | 'sfpu';

/** Visual theme modes supported by `web/styles/themes.css`. */
export type ThemeMode = 'auto' | 'dark' | 'light' | 'high-contrast';

/** SSA value display formats in the lane debugger table. */
export type SlotFormat = 'hex' | 'u32' | 'i32' | 'u64' | 'f32' | 'f64';

/** Scratch memory seed modes matching `latimer run` and `latimer doctor`. */
export type SeedMode = 'ltrun' | 'doctor' | 'zero';

/** Primary responsive mobile/narrow-viewport pane tab identifiers. */
export type MobilePaneTab = 'guest' | 'ir' | 'host' | 'run' | 'why';

/** Guest inspector sub-tab identifiers. */
export type GuestSubTab = 'source' | 'elf' | 'fatbin';

/** Host backend sub-tab identifiers. */
export type HostSubTab = 'code' | 'hex' | 'stats';

/** Bottom runner/debugger drawer sub-tab identifiers. */
export type RunnerSubTab = 'runner' | 'lanes' | 'memory' | 'trace' | 'why';

/** Numeric host selector ordinal expected by `ltw_emit` in `tools/ltwasm.c`. */
export const HOST_ORDINAL: Readonly<Record<HostBackendId, number>> = {
  'x86-64': 0,
  aarch64: 1,
  rv64: 2,
  z: 3,
  spv: 4,
  amd: 5,
  nv: 6,
  sfpu: 7,
};

/** Metadata returned by `ltw_ver` describing the loaded Wasm build. */
export interface LatimerVersionInfo {
  /** Semantic version string (`LT_VERSION`). */
  readonly version: string;
  /** Total Lingua IR opcode count (`lt_ir_opn`). */
  readonly irOps: number;
  /** Total refusal reason count in `spec/why/codes.spec` (`lt_why_msgn`). */
  readonly whyCount: number;
  /** Total optimisation flag count in `spec/cfg/flags.spec` (`lt_cfg_optn`). */
  readonly optCount: number;
  /** Total runtime knob count in `spec/cfg/flags.spec` (`lt_cfg_knbn`). */
  readonly knobCount: number;
  /** Supported guest ISA identifiers. */
  readonly guests: readonly GuestIsa[];
  /** Supported host backend identifiers. */
  readonly hosts: readonly HostBackendId[];
}

/** Preset optimisation level descriptor from `spec/cfg/flags.spec`. */
export interface OptLevelMeta {
  /** Optimisation preset ordinal (`0..3`). */
  readonly level: number;
  /** Default bitmask of optimisation flags enabled at `level`. */
  readonly mask: number;
  /** Human-readable summary of the optimisation preset. */
  readonly text: string;
}

/** Individual optimisation switch descriptor from `spec/cfg/flags.spec`. */
export interface OptFlagMeta {
  /** Switch ordinal (`lt_cflg_t.id`). */
  readonly id: number;
  /** Short CLI/env switch name (`lt_cflg_t.name`). */
  readonly name: string;
  /** Minimum preset level that turns this switch on by default. */
  readonly level: number;
  /** Single-bit flag mask (`1 << id`). */
  readonly bit: number;
  /** Bitmask of prerequisite switches automatically enabled alongside this switch. */
  readonly need: number;
  /** Non-zero when the switch requires explicit `+name` opt-in. */
  readonly optin: number;
  /** Human-readable description of what the pass does. */
  readonly text: string;
  /** Floating-point/memory model note, if any. */
  readonly model: string;
}

/** Runtime configuration knob descriptor from `spec/cfg/flags.spec`. */
export interface ConfigKnobMeta {
  /** Knob ordinal (`0 .. LT_CV_COUNT - 1`). */
  readonly id: number;
  /** Environment variable name (`LT_*`). */
  readonly name: string;
  /** Human-readable description of the knob. */
  readonly text: string;
}

/** Complete optimisation catalogue returned by `ltw_opts`. */
export interface OptCatalogue {
  /** Preset optimisation levels `O0..O3`. */
  readonly levels: readonly OptLevelMeta[];
  /** Individual optimisation switches. */
  readonly flags: readonly OptFlagMeta[];
  /** Runtime configuration knobs. */
  readonly knobs: readonly ConfigKnobMeta[];
}

/** Static refusal code entry from `spec/why/codes.spec`. */
export interface WhyCodeMeta {
  /** Numeric refusal reason ID (`1..318`). */
  readonly code: number;
  /** Symbolic `W_*` refusal identifier. */
  readonly name: string;
  /** Subsystem layer/stage short name (`fe`, `ir`, `be`, etc.). */
  readonly stage: string;
  /** Booth-compatible abend stage identifier (`ABD_*`). */
  readonly abdName: string;
  /** Human-readable explanation from `spec/why/codes.spec`. */
  readonly text: string;
}

/** Hardware provenance citation row from `lt_prov`. */
export interface ProvenanceRow {
  /** Guest or host ISA identifier. */
  readonly isa: string;
  /** Generated `tables/` or `spec/` table name. */
  readonly table: string;
  /** Upstream hardware manual, commit, or probe citation (`spec/SOURCES.md`). */
  readonly source: string;
}

/** Complete refusal and provenance catalogue returned by `ltw_whys`. */
export interface WhyCatalogue {
  /** All 318 numbered refusal definitions. */
  readonly codes: readonly WhyCodeMeta[];
  /** Hardware provenance table citations. */
  readonly provenance: readonly ProvenanceRow[];
}

/** Structured diagnostic record recorded when a stage refuses (`lt_wrec_t`). */
export interface WhyRecord {
  /** Numeric refusal code (`lt_wrec_t.code`). */
  readonly code: number;
  /** Symbolic `W_*` refusal name. */
  readonly name: string;
  /** Subsystem stage name. */
  readonly stage: string;
  /** Booth-compatible abend code name. */
  readonly abdName: string;
  /** Human-readable refusal description. */
  readonly text: string;
  /** Negative `lt_res_t` error category. */
  readonly res: number;
  /** Source line or byte offset (`lt_wrec_t.at`). */
  readonly at: number;
  /** First numeric diagnostic parameter (`lt_wrec_t.a`). */
  readonly a: number;
  /** Second numeric diagnostic parameter (`lt_wrec_t.b`). */
  readonly b: number;
  /** Offending mnemonic, symbol, or token (`lt_wrec_t.what`). */
  readonly what: string;
}

/** Active refusal snapshot returned by `ltw_why`. */
export interface WhySnapshot {
  /** Count of additional refusal records dropped after ring saturation. */
  readonly lost: number;
  /** Retained structured refusal records in chronological order. */
  readonly records: readonly WhyRecord[];
}

/** Parameter descriptor entry within a kernel's parameter block (`lt_kprm_t`). */
export interface KernelParamEntry {
  /** Byte offset within the kernel parameter block. */
  readonly offset: number;
  /** Parameter width in bytes. */
  readonly size: number;
  /** Parameter classification (`ptr`, `val`, `hidden`, etc.). */
  readonly kind: string;
}

/** Summary of a single kernel or device function inside a container. */
export interface KernelSummary {
  /** Container entrypoint/symbol ordinal. */
  readonly index: number;
  /** Kernel entrypoint name. */
  readonly name: string;
  /** Machine-code byte length (`0` for text PTX). */
  readonly size: number;
  /** Number of declared kernel parameters. */
  readonly params: number;
  /** Total parameter block byte size. */
  readonly paramBytes: number;
  /** Static shared/group memory requirement in bytes. */
  readonly smem: number;
  /** Per-lane local/private memory requirement in bytes. */
  readonly lmem: number;
  /** Ordered parameter block layout entries. */
  readonly paramLayout: readonly KernelParamEntry[];
}

/** ELF64 section header entry (`lt_sect_t`). */
export interface ElfSectionInfo {
  /** Section name from `.shstrtab`. */
  readonly name: string;
  /** ELF `sh_type` numeric value. */
  readonly type: number;
  /** ELF `sh_flags` bitmask. */
  readonly flags: number;
  /** File byte offset (`sh_offset`). */
  readonly off: number;
  /** Section byte size (`sh_size`). */
  readonly size: number;
}

/** ELF64 symbol table entry (`lt_sym_t`). */
export interface ElfSymbolInfo {
  /** Symbol name from `.strtab`. */
  readonly name: string;
  /** Symbol value/address (`st_value`). */
  readonly val: number;
  /** Symbol byte size (`st_size`). */
  readonly size: number;
  /** Owning section index (`st_shndx`). */
  readonly sect: number;
  /** Binding and type byte (`st_info`). */
  readonly info: number;
}

/** ELF64 relocation entry (`lt_rel_t`). */
export interface ElfRelocInfo {
  /** Target section index. */
  readonly sect: number;
  /** Byte offset within target section (`r_offset`). */
  readonly off: number;
  /** Architecture relocation type (`r_type`). */
  readonly type: number;
  /** Referenced symbol table index. */
  readonly sym: number;
  /** Resolved symbol name, if in bounds. */
  readonly symName: string;
  /** Signed relocation addend (`r_addend`). */
  readonly add: number;
}

/** Parsed guest container metadata returned by `ltw_insp`. */
export interface ContainerInspection {
  /** Detected guest ISA (`ptx`, `sass`, `gcn`, `ttx`, or `unknown`). */
  readonly isa: string;
  /** ELF `e_machine` code (`0` for non-ELF inputs). */
  readonly machine: number;
  /** ELF `e_flags` word (`0` for non-ELF inputs). */
  readonly eflags: number;
  /** ELF OS/ABI version byte. */
  readonly abi: number;
  /** Internal Latimer target enum ordinal (`lt_stgt_t`, `lt_gtgt_t`, or `lt_tarch_t`). */
  readonly target: number;
  /** Human-readable target architecture string (`sm_89`, `gfx942`, `wormhole`, etc.). */
  readonly targetName: string;
  /** Discovered kernel entrypoints and parameter descriptors. */
  readonly kernels: readonly KernelSummary[];
  /** ELF64 section headers. */
  readonly sections: readonly ElfSectionInfo[];
  /** ELF64 symbol table entries. */
  readonly symbols: readonly ElfSymbolInfo[];
  /** ELF64 relocation entries. */
  readonly relocations: readonly ElfRelocInfo[];
}

/** Embedded member descriptor inside an NVIDIA fatbin (`lt_fent_t`). */
export interface FatbinMember {
  /** Zero-based member index inside the fatbin archive. */
  readonly index: number;
  /** Payload kind (`'ptx'` text or `'cubin'` ELF). */
  readonly kind: 'ptx' | 'cubin';
  /** SM target number (e.g. `89` for `sm_89`). */
  readonly arch: number;
  /** Compressed payload byte length inside the fatbin. */
  readonly compressedSize: number;
  /** Uncompressed payload byte length after LZ4/Zstd decompression. */
  readonly uncompressedSize: number;
  /** Compression algorithm code (`0` uncompressed, LZ4, or Zstd). */
  readonly comp: number;
}

/** Bit-level mismatch entry from SASS/AMDGCN round-trip verification (`ltw_rtrip`). */
export interface RoundTripDiff {
  /** Byte offset of the mismatched instruction word. */
  readonly offset: number;
  /** Hexadecimal XOR difference in low 64/32 bits. */
  readonly xorLo: string;
  /** Hexadecimal XOR difference in high 64 bits (`"0"` for 32-bit words). */
  readonly xorHi: string;
}

/** Summary of `decode -> print -> re-assemble -> bit-diff` verification. */
export interface RoundTripReport {
  /** Total instructions checked. */
  readonly total: number;
  /** Count of instructions that round-tripped bit-identically. */
  readonly exact: number;
  /** Count of instructions with any bit difference. */
  readonly mismatches: number;
  /** Individual XOR diff records (up to 64). */
  readonly diffs: readonly RoundTripDiff[];
}

/** Single lowered Lingua IR instruction with source provenance (`lt_bin_t`). */
export interface IrInstructionView {
  /** Zero-based instruction index inside `lt_blk_t.ins`. */
  readonly idx: number;
  /** Lingua opcode mnemonic from `spec/ir/ops.spec`. */
  readonly op: string;
  /** Lingua data type name (`i32`, `f32`, `u64`, `pred`, etc.). */
  readonly ty: string;
  /** Lingua opcode category (`arith`, `bit`, `mem`, `ctrl`, `lane`, `exec`, `atom`, etc.). */
  readonly cls: string;
  /** Instruction metadata flags (`LT_IF_*`). */
  readonly flags: number;
  /** Guest source line or byte offset (`lt_bin_t.line`). */
  readonly line: number;
  /** Number of active SSA/label operands (`0..5`). */
  readonly na: number;
  /** Operand SSA value or label indices. */
  readonly a: readonly number[];
  /** Immediate constant, mode, memory order, or sysreg payload. */
  readonly imm: number;
  /** Formatted single-line Lingua instruction text. */
  readonly text: string;
}

/** Label target inside a lowered Lingua IR block (`lt_blbl_t`). */
export interface IrLabelView {
  /** Numeric label ID (`L0..LN`). */
  readonly id: number;
  /** Symbolic guest block label name. */
  readonly name: string;
  /** Target instruction index within `ops`. */
  readonly at: number;
}

/** Structured lowered Lingua IR block returned by `ltw_ir`. */
export interface IrBlockView {
  /** Lowered kernel name. */
  readonly name: string;
  /** Instruction count (`lt_blk_t.nins`). */
  readonly nins: number;
  /** SSA value slot count (`lt_blk_t.nval`). */
  readonly nval: number;
  /** Basic-block label count (`lt_blk_t.nlbl`). */
  readonly nlbl: number;
  /** Terminator count (`lt_blk_t.nterm`). */
  readonly nterm: number;
  /** Wavefront width (`0`, `32`, or `64`). */
  readonly wave: number;
  /** Per-lane local memory size in bytes. */
  readonly lmem: number;
  /** Per-group shared memory size in bytes. */
  readonly smem: number;
  /** Module global constant data size in bytes. */
  readonly gmem: number;
  /** Active `LT_OPT` bitmask applied when building this block. */
  readonly optMask: number;
  /** Full multi-line formatted Lingua IR listing text. */
  readonly listing: string;
  /** Structured per-instruction views with provenance. */
  readonly ops: readonly IrInstructionView[];
  /** Resolved block label targets. */
  readonly labels: readonly IrLabelView[];
}

/** Structured backend metrics returned by `ltw_hmeta`. */
export interface HostMetrics {
  /** Emitted host backend identifier. */
  readonly host: HostBackendId;
  /** Recommended file extension for downloading the artefact (`.cubin`, `.hsaco`, `.spv`, `.mlc`, `.bin`). */
  readonly ext: string;
  /** Emitted machine-code or source byte size. */
  readonly codeBytes: number;
  /** Downloadable container/artefact byte size. */
  readonly artefactBytes: number;
  /** Host-specific metrics (frame/slab/stride, GPRs, SPIR-V caps, ISA extensions, etc.). */
  readonly details: Readonly<Record<string, number | string | Readonly<Record<string, number>>>>;
}

/** Emitted host backend result containing listing text, binary bytes, and metrics. */
export interface HostEmitOutput {
  /** Target host backend identifier. */
  readonly host: HostBackendId;
  /** Subtarget ordinal used during emission. */
  readonly subtarget: number;
  /** Human-readable host assembly, HLASM, SPIR-V disassembly, or word listing. */
  readonly text: string;
  /** Raw downloadable artefact bytes (`.cubin`, `.hsaco`, `.spv`, `.mlc`, or `.bin`). */
  readonly binary: Uint8Array;
  /** Structured emission statistics. */
  readonly metrics: HostMetrics;
}

/** Full result of translating a guest kernel to Lingua IR and selected host(s). */
export interface TranslationBundle {
  /** Lowered Lingua IR block under the active `LT_OPT` configuration. */
  readonly ir: IrBlockView;
  /** Unoptimised (`O0`) instruction count for computing the `LT_OPT` delta badge. */
  readonly baselineIrCount: number;
  /** Unoptimised (`O0`) SSA value count for computing the `LT_OPT` delta badge. */
  readonly baselineValCount: number;
  /** Primary emitted host backend output. */
  readonly primaryHost: HostEmitOutput;
  /** Optional secondary host backend output when Compare Two Hosts is active. */
  readonly compareHost: HostEmitOutput | null;
  /** Disassembled or formatted guest source text for provenance cross-highlighting. */
  readonly guestDisassembly: string;
}

/** Explicit scalar or buffer argument override for a kernel parameter. */
export interface ArgOverride {
  /** Zero-based kernel parameter index. */
  readonly index: number;
  /** Low 32-bit word (or byte offset from `SCR + HEAD` when `hi === 0xFFFFFFFF`). */
  readonly lo: number;
  /** High 32-bit word (`0xFFFFFFFF` marks a scratch-buffer-relative pointer). */
  readonly hi: number;
}

/** Bounded kernel launch configuration for `lt_ivm` execution and stepping. */
export interface LaunchConfig {
  /** Grid X dimension (`1..256`). */
  readonly gx: number;
  /** Grid Y dimension. */
  readonly gy: number;
  /** Grid Z dimension. */
  readonly gz: number;
  /** Work-group X lane count (`1..1024`). */
  readonly lx: number;
  /** Work-group Y lane count. */
  readonly ly: number;
  /** Work-group Z lane count. */
  readonly lz: number;
  /** Scratch buffer fill pattern (`ltrun`, `doctor`, or `zero`). */
  readonly seedMode: SeedMode;
  /** Bitmask of enabled `lt_obs` observation classes (`LT_OC_*`). */
  readonly obsMask: number;
  /** Optional per-argument scalar or buffer overrides. */
  readonly argOverrides: readonly ArgOverride[];
}

/** Observation event record captured by `lt_obs`. */
export interface ObsEvent {
  /** Symbolic observation event name (`step`, `load`, `store`, etc.). */
  readonly ev: string;
  /** Linear lane index that emitted the event. */
  readonly lane: number;
  /** Instruction index or offset (`lt_orec_t.at`). */
  readonly at: number;
  /** First event payload word (`lt_orec_t.a`). */
  readonly a: number;
  /** Second event payload word (`lt_orec_t.b`). */
  readonly b: number;
}

/** 16-byte modified scratch memory diff row comparing `SEED` vs `SCR`. */
export interface ScratchDiffRow {
  /** Byte offset within the 1 MiB `SCR` arena. */
  readonly offset: number;
  /** Parameter buffer ordinal (`0..nbuf-1`, or `-1` if outside parameter buffers). */
  readonly bufferIndex: number;
  /** Original 16 bytes from `SEED` prior to execution. */
  readonly beforeBytes: Uint8Array;
  /** Modified 16 bytes from `SCR` after execution. */
  readonly afterBytes: Uint8Array;
}

/** Result of running or single-stepping a kernel via `lt_ivm`. */
export interface ExecutionReport {
  /** `lt_res_t` return code (`0` on clean completion or debugger pause). */
  readonly rc: number;
  /** 16-hex-character 64-bit FNV-1a digest over `SCR[0..1MiB)` matching `latimer run`. */
  readonly digest: string;
  /** Total scalar/wave instruction steps executed across lanes. */
  readonly ran: number;
  /** Whether execution paused cleanly on a debugger step budget or breakpoint. */
  readonly hit: boolean;
  /** Whether execution halted on an out-of-bounds memory fence violation. */
  readonly wild: boolean;
  /** Active lane index reported by `lt_dblan()`. */
  readonly lane: number;
  /** Current Lingua IR instruction index reported by `lt_dbop()`. */
  readonly op: number;
  /** Number of pointer buffers allocated in `SCR + HEAD`. */
  readonly nbuf: number;
  /** Byte stride between pointer buffers in `SCR + HEAD`. */
  readonly gap: number;
  /** Low 32 bits of the 64-lane wave execution mask around `selectedLane`. */
  readonly activeMaskLo: number;
  /** High 32 bits of the 64-lane wave execution mask around `selectedLane`. */
  readonly activeMaskHi: number;
  /** Low 32-bit SSA value words for `selectedLane`. */
  readonly laneSlotsLo: readonly number[];
  /** High 32-bit SSA value words for `selectedLane`. */
  readonly laneSlotsHi: readonly number[];
  /** Up to 64 16-byte scratch rows modified relative to `SEED`. */
  readonly diffs: readonly ScratchDiffRow[];
  /** Total modified byte count across the entire 1 MiB scratch arena. */
  readonly totalChangedBytes: number;
  /** Total observation events seen (`lt_otot()`). */
  readonly obsTotal: number;
  /** Observation events retained in the ring (`lt_on()`). */
  readonly obsKept: number;
  /** Observation events dropped due to ring capacity (`lt_olost()`). */
  readonly obsLost: number;
  /** Retained observation event records. */
  readonly events: readonly ObsEvent[];
}

/** Curated sample kernel entry loaded from `samples/samples.json`. */
export interface SampleEntry {
  /** Unique sample identifier (matching filename). */
  readonly id: string;
  /** Basename of the sample artefact in `tests/kernels/`. */
  readonly file: string;
  /** Relative fetch URL under `web/dist/samples/`. */
  readonly url: string;
  /** Guest ISA of the sample (`ptx`, `sass`, `gcn`, or `ttx`). */
  readonly guest: GuestIsa;
  /** Optgroup category heading in the Sample Picker. */
  readonly group: string;
  /** Whether the sample is a binary ELF container (`true`) or UTF-8 text (`false`). */
  readonly binary: boolean;
  /** Human-readable title displayed in the picker. */
  readonly title: string;
  /** Concise description of what the kernel demonstrates. */
  readonly description: string;
  /** Exact file size in bytes. */
  readonly size: number;
  /** Lowercase hex SHA-256 file checksum. */
  readonly sha256: string;
  /** Lowercase 16-hex-digit 64-bit FNV-1a file checksum. */
  readonly fnv1a64: string;
}

/** Persisted non-sensitive UI preferences stored in `localStorage`. */
export interface UiPreferences {
  /** Selected color theme mode (`auto`, `dark`, `light`, `high-contrast`). */
  readonly theme: ThemeMode;
  /** Code typography scale percentage (`85..150`). */
  readonly fontScalePercent: number;
  /** Whether typing in the guest editor triggers debounced live translation. */
  readonly autoTranslate: boolean;
  /** Whether `Tab` inserts 2 spaces (`true`) or moves keyboard focus (`false`, WCAG 2.1.2). */
  readonly tabIndentMode: boolean;
  /** Desktop width percentage of the Guest Input column (`15..70`). */
  readonly guestSplitPercent: number;
  /** Desktop width percentage of the Lingua IR column (`15..70`). */
  readonly irSplitPercent: number;
  /** Height percentage of the bottom Runner drawer (`18..75`). */
  readonly runnerHeightPercent: number;
}

/** Shareable workbench permalink state encoded in `window.location.hash`. */
export interface ShareableUrlState {
  /** Selected curated sample ID (when `inlineSource` is empty). */
  readonly sampleId: string;
  /** Optional inline UTF-8 guest source snippet (`<= 8 KiB`). */
  readonly inlineSource: string;
  /** Active guest input mode. */
  readonly mode: GuestInputMode;
  /** Primary target host backend ID. */
  readonly host: HostBackendId;
  /** Optional secondary comparison host backend ID (`''` when disabled). */
  readonly compareHost: HostBackendId | '';
  /** Active `LT_OPT` specification string. */
  readonly optSpec: string;
  /** Work-group lane count (`1..1024`). */
  readonly lanes: number;
  /** Selected visual theme mode. */
  readonly theme: ThemeMode;
  /** Active mobile/narrow-viewport pane tab. */
  readonly activeTab: MobilePaneTab;
}
