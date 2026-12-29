(* ltgen.ml — turns spec/ into tables/.

   Reads the target list and every format spec, emits one flat instruction
   table, one target-by-opcode index, the operand field layouts, and a
   format dispatch list with one row per target sorted so the most
   specific encoding is tried first. Plain C, no macros.

   (c) 2026 Zane Hambly. *)

let die path msg = prerr_endline (path ^ ": " ^ msg); exit 1

(* ---- Lexing ---- *)

let words line =
  let cut = match String.index_opt line '#' with
    | Some i -> String.sub line 0 i
    | None   -> line in
  String.split_on_char ' ' (String.map (fun c -> if c = '\t' then ' ' else c) cut)
  |> List.filter (fun s -> s <> "")

let lines path =
  let ic = open_in path in
  let rec go acc =
    match input_line ic with
    | l -> go (words l :: acc)
    | exception End_of_file -> close_in ic; List.rev acc
  in
  List.filter (fun w -> w <> []) (go [])

(* ---- Targets ---- *)

type tgt = { tname : string; tnote : string }

let read_targets path =
  lines path
  |> List.filter_map (function
       | "target" :: n :: rest -> Some { tname = n; tnote = String.concat " " rest }
       | "target" :: []        -> die path "target with no name"
       | w :: _                -> die path ("unexpected directive " ^ w)
       | []                    -> None)

let cname t = "LT_G_" ^ String.uppercase_ascii t

let idx_of tgts name =
  let rec go i = function
    | []                         -> None
    | t :: _ when t.tname = name -> Some i
    | _ :: r                     -> go (i + 1) r
  in go 0 tgts

(* ---- Formats ---- *)

type insn = { mnem : string; op : int; lo : string; hi : string; flags : string list;
              pin : (string * int) option }

type span = { slo : string; shi : string }

type mt  = { mhi : int; mlo : int; mv : int; mspan : span }
type fld = { fnm : string; fhi : int; flo : int; fspan : span }

type fmt = {
  fname  : string;
  widths : (int * span) list;
  mts    : mt list;
  flds   : fld list;
  ins    : insn list;
  src    : string;
  prov   : string;
}

let flag_of path = function
  | "branch"  -> "LT_F_BRANCH"
  | "exit"    -> "LT_F_EXIT"
  | "uncond"  -> "LT_F_UNCOND"
  | "diverge" -> "LT_F_DIVERGE"
  | "wait"    -> "LT_F_WAIT"
  | f         -> die path ("unknown flag " ^ f)

let bits path s =
  match String.index_opt s ':' with
  | None -> let b = int_of_string s in (b, b)
  | Some i ->
    (int_of_string (String.sub s 0 i),
     int_of_string (String.sub s (i + 1) (String.length s - i - 1)))

let range path s =
  match String.index_opt s '.' with
  | None -> (s, s)
  | Some i ->
    let n = String.length s in
    if n < i + 2 || s.[i + 1] <> '.' then die path ("malformed range " ^ s);
    (String.sub s 0 i, String.sub s (i + 2) (n - i - 2))

let all = { slo = ""; shi = "" }

let span_of path = function
  | []              -> all
  | [ "in"; r ]     -> let (l, h) = range path r in { slo = l; shi = h }
  | w :: _          -> die path ("unexpected token " ^ w)

let within tgts t s =
  let last = List.length tgts - 1 in
  let a = if s.slo = "" then 0 else
      match idx_of tgts s.slo with Some a -> a | None -> -1 in
  let b = if s.shi = "" then last else
      match idx_of tgts s.shi with Some b -> b | None -> -1 in
  a >= 0 && b >= 0 && t >= a && t <= b

let read_fmt path =
  let nm = ref "" and pv = ref "" in
  let wd = ref [] and mts = ref [] and flds = ref [] and acc = ref [] in
  List.iter (fun w ->
    match w with
    | "format" :: f :: _ -> nm := f
    | "source" :: s :: _ -> pv := s
    | "width" :: n :: rest -> wd := (int_of_string n, span_of path rest) :: !wd
    | "match" :: r :: "=" :: v :: rest ->
      let (hi, lo) = bits path r in
      mts := { mhi = hi; mlo = lo; mv = int_of_string v; mspan = span_of path rest } :: !mts
    | "field" :: n :: r :: rest ->
      let (hi, lo) = bits path r in
      if hi < lo || hi > 95 then die path ("bad field range for " ^ n);
      flds := { fnm = n; fhi = hi; flo = lo; fspan = span_of path rest } :: !flds
    | "isa" :: _ -> ()
    | "insn" :: name :: rest ->
      let op = ref (-1) and lo = ref "" and hi = ref "" and fl = ref [] in
      let pn = ref None in
      let rec scan = function
        | [] -> ()
        | a :: r when String.length a > 3 && String.sub a 0 3 = "op=" ->
          op := int_of_string (String.sub a 3 (String.length a - 3)); scan r
        | "in" :: rng :: r -> let (l, h) = range path rng in lo := l; hi := h; scan r
        | "rel" :: _ :: r  -> fl := "LT_F_REL" :: !fl; scan r
        | "pin" :: kv :: r ->
          (match String.index_opt kv '=' with
           | None -> die path (name ^ ": pin wants field=value")
           | Some i ->
             pn := Some (String.sub kv 0 i,
                         int_of_string
                           (String.sub kv (i + 1) (String.length kv - i - 1))));
          scan r
        | "is" :: r ->
          let rec take = function
            | [] -> []
            | ("rel" :: _) as t -> t
            | f :: t -> fl := flag_of path f :: !fl; take t
          in scan (take r)
        | a :: _ -> die path ("unexpected token " ^ a)
      in
      scan rest;
      if !op < 0 then die path (name ^ " has no op=");
      if !lo = "" then die path (name ^ " has no in-range");
      acc := { mnem = name; op = !op; lo = !lo; hi = !hi; flags = List.rev !fl;
               pin = !pn } :: !acc
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  if !nm = "" then die path "no format line";
  if !pv = "" then die path "no source line; every format states where it came from";
  if !wd = [] then die path "no width line";
  if !mts = [] then die path "no match line";
  if not (List.exists (fun f -> f.fnm = "op") !flds) then die path "no field op";
  { fname = !nm; widths = List.rev !wd; mts = List.rev !mts; flds = List.rev !flds;
    ins = List.rev !acc; src = path; prov = !pv }

let popcount n =
  let rec go acc v = if v = 0 then acc else go (acc + (v land 1)) (v lsr 1) in
  go 0 n

(* ---- Field names ---- *)

let fid_of ids n =
  let rec go i = function
    | []                -> None
    | x :: _ when x = n -> Some i
    | _ :: r            -> go (i + 1) r
  in go 0 ids

let field_ids fmts =
  List.fold_left (fun ids f ->
    List.fold_left (fun ids x ->
      if List.mem x.fnm ids then ids else ids @ [x.fnm]) ids f.flds) [] fmts

let fcname n = "LT_GF_" ^ String.uppercase_ascii n

(* ---- Per-target rows ---- *)

type row = {
  rfmt   : fmt;
  rtgt   : int;
  rmask  : int;
  rsig   : int;
  rndw   : int;
  roplo  : int;
  ropn   : int;
  rflds  : fld list;
}

let row_of path tgts f t =
  let mask = ref 0 and sign = ref 0 in
  List.iter (fun m ->
    if within tgts t m.mspan then begin
      if m.mhi > 31 then die path "match bits must sit in the first dword";
      mask := !mask lor (((1 lsl (m.mhi - m.mlo + 1)) - 1) lsl m.mlo);
      sign := !sign lor (m.mv lsl m.mlo)
    end) f.mts;
  if !mask = 0 then None
  else begin
    let ndw = match List.filter (fun (_, s) -> within tgts t s) f.widths with
      | [ (w, _) ] -> w / 32
      | []         -> die path "no width for a target the match covers"
      | _          -> die path "two widths for one target" in
    let flds = List.filter (fun x -> within tgts t x.fspan) f.flds in
    let op = match List.filter (fun x -> x.fnm = "op") flds with
      | [ o ] -> o
      | []    -> die path "no field op for a target the match covers"
      | _     -> die path "two op fields for one target" in
    if op.fhi > 31 then die path "the op field must sit in the first dword";
    List.iter (fun x ->
      if x.fhi >= ndw * 32 then die path (x.fnm ^ " reaches past the format width")) flds;
    Some { rfmt = f; rtgt = t; rmask = !mask; rsig = !sign; rndw = ndw;
           roplo = op.flo; ropn = 1 lsl (op.fhi - op.flo + 1); rflds = flds }
  end

(* ---- Emission ---- *)

let emit_tgt path spec pre guard ty tgts =
  let out = open_out_bin path in
  Printf.fprintf out
    "/* Generated from %s by gen/ltgen.ml. Do not edit. */
/* Seriously, do not edit these! */

" spec;
  Printf.fprintf out "#ifndef %s
#define %s

typedef enum {
" guard guard;
  Printf.fprintf out "    %sUNK = 0,
" pre;
  List.iter (fun t ->
    let n = pre ^ String.uppercase_ascii t.tname in
    if t.tnote = "" then Printf.fprintf out "    %s,
" n
    else Printf.fprintf out "    %-14s /* %s */
" (n ^ ",") t.tnote) tgts;
  Printf.fprintf out "    %sCOUNT
} %s;

#endif
" pre ty;
  close_out out

let emit_fld path ids =
  let out = open_out_bin path in
  Printf.fprintf out
    "/* Generated from the field lines of spec/gcn by gen/ltgen.ml. Do not edit. */\n/* The spec is upstairs. */\n\n";
  output_string out "#ifndef LT_GCN_FLD_H\n#define LT_GCN_FLD_H\n\ntypedef enum {\n";
  List.iter (fun n -> Printf.fprintf out "    %s,\n" (fcname n)) ids;
  output_string out "    LT_GF_COUNT\n} lt_gfid_t;\n\n#endif\n";
  close_out out

let emit_tab path tgts fmts ids =
  let ntgt = List.length tgts + 1 in
  let last = match List.rev tgts with t :: _ -> t.tname | [] -> "" in

  let nins = ref 0 and nidx = ref 0 in
  let laid = ref [] in

  List.iter (fun f ->
    let stride = List.fold_left (fun m x ->
        if x.fnm = "op" then max m (1 lsl (x.fhi - x.flo + 1)) else m) 0 f.flds in
    let base = !nins in
    let tbl  = Array.make (ntgt * stride) (-1) in
    List.iteri (fun k i ->
      let hi = if i.hi = "" then last else i.hi in
      let a = match idx_of tgts i.lo with Some a -> a + 1
              | None -> die f.src ("unknown target " ^ i.lo) in
      let b = match idx_of tgts hi with Some b -> b + 1
              | None -> die f.src ("unknown target " ^ hi) in
      if b < a then die f.src (i.mnem ^ " has an inverted range");
      for t = a to b do
        let opn = match row_of f.src tgts f (t - 1) with
          | Some r -> r.ropn
          | None -> die f.src (Printf.sprintf "%s is listed on %s, which the format does not cover"
                                 i.mnem (List.nth tgts (t - 1)).tname) in
        if i.op >= opn then
          die f.src (Printf.sprintf "%s op 0x%X exceeds the %s op field on %s"
                       i.mnem i.op f.fname (List.nth tgts (t - 1)).tname);
        let slot = t * stride + i.op in
        if tbl.(slot) >= 0 then
          die f.src (Printf.sprintf "%s and %s both claim %s op 0x%02X on %s"
                       i.mnem (List.nth f.ins (tbl.(slot) - base)).mnem
                       f.fname i.op (List.nth tgts (t - 1)).tname);
        tbl.(slot) <- base + k
      done) f.ins;
    laid := (f, stride, !nidx, tbl) :: !laid;
    nins := !nins + List.length f.ins;
    nidx := !nidx + ntgt * stride) fmts;

  let laid = List.rev !laid in

  let rows = List.concat_map (fun (f, stride, xb, _) ->
      List.filter_map (fun t ->
        match row_of f.src tgts f t with
        | Some r -> Some (r, stride, xb)
        | None   -> None) (List.init (List.length tgts) (fun i -> i))) laid in
  let rows = List.stable_sort
      (fun (a, _, _) (b, _, _) -> compare (popcount b.rmask) (popcount a.rmask)) rows in

  let out  = open_out_bin path in
  Printf.fprintf out "/* Generated from %s by gen/ltgen.ml. Do not edit. */\n/* You are looking at output, not input. */\n\n"
    (String.concat ", " (List.map (fun f -> f.src) fmts));
  output_string out "#include \"lt_gcn.h\"\n\n";

  output_string out "const char *const lt_gcn_fnm[] = {\n";
  List.iter (fun n -> Printf.fprintf out "    \"%s\",\n" n) ids;
  output_string out "};\n\n";

  output_string out "const lt_gfld_t lt_gcn_fld[] = {\n";
  let nfld = ref 0 in
  let rows = List.map (fun (r, stride, xb) ->
      let fb = !nfld in
      List.iter (fun x ->
        let id = match fid_of ids x.fnm with Some i -> i | None -> die r.rfmt.src x.fnm in
        Printf.fprintf out "    { %-14s %2u, %2u },\n" (fcname x.fnm ^ ",") x.fhi x.flo;
        ignore id) r.rflds;
      nfld := !nfld + List.length r.rflds;
      (r, stride, xb, fb)) rows in
  output_string out "};\n\n";

  output_string out "const lt_gfmt_t lt_gcn_fmt[] = {\n";
  List.iter (fun (r, stride, xb, fb) ->
    Printf.fprintf out
      "    { 0x%08Xu, 0x%08Xu, %4uu, %2uu, %4uu, %5uu, %4uu, %2uu, %-14s %uu, \"%s\", \"%s\" },\n"
      r.rmask r.rsig r.ropn r.roplo stride xb fb (List.length r.rflds)
      (cname (List.nth tgts r.rtgt).tname ^ ",") r.rndw r.rfmt.fname r.rfmt.prov) rows;
  output_string out "};\n\n";
  output_string out
    "const uint32_t lt_gcn_fmtn =\n    (uint32_t)(sizeof lt_gcn_fmt / sizeof lt_gcn_fmt[0]);\n\n";

  output_string out "const lt_gi_t lt_gcn_ins[] = {\n";
  List.iter (fun (f, _, _, _) ->
    Printf.fprintf out "    /* %s */\n" f.fname;
    List.iter (fun i ->
      let hi = if i.hi = "" then last else i.hi in
      let fl = match i.flags with [] -> "0u" | l -> String.concat " | " l in
      let (pm, pv) = match i.pin with
        | None -> (0, 0)
        | Some (n, v) ->
          (match List.sort_uniq compare
                   (List.filter_map
                      (fun x -> if x.fnm = n then Some (x.fhi, x.flo) else None)
                      f.flds) with
           | [(fh, fo)] ->
             let w = fh - fo + 1 in
             if fh > 31 then die f.src (n ^ " is not in the first word");
             if v < 0 || v >= 1 lsl w then
               die f.src (n ^ " pin is out of range");
             (((1 lsl w) - 1) lsl fo, v lsl fo)
           | []  -> die f.src (i.mnem ^ " pins unknown field " ^ n)
           | _   ->
             die f.src (i.mnem ^ " pins a field that moves by target")) in
      Printf.fprintf out
        "    { 0x%03Xu, %-14s %-14s %-40s 0x%08Xu, 0x%08Xu, \"%s\", \"%s\" },\n"
        i.op (cname i.lo ^ ",") (cname hi ^ ",") (fl ^ ",") pm pv i.mnem
        f.fname) f.ins) laid;
  output_string out "};\n\n";
  output_string out
    "const uint32_t lt_gcn_insn =\n    (uint32_t)(sizeof lt_gcn_ins / sizeof lt_gcn_ins[0]);\n\n";

  output_string out "const int16_t lt_gcn_idx[] = {\n";
  List.iter (fun (f, stride, _, tbl) ->
    Printf.fprintf out "    /* ---- %s ---- */\n" f.fname;
    for t = 0 to ntgt - 1 do
      let nm = if t = 0 then "LT_G_UNK" else cname (List.nth tgts (t - 1)).tname in
      Printf.fprintf out "    /* %s */\n   " nm;
      for o = 0 to stride - 1 do
        Printf.fprintf out " %4d," tbl.(t * stride + o);
        if (o + 1) mod 16 = 0 && o + 1 < stride then output_string out "\n   "
      done;
      output_string out "\n"
    done) laid;
  output_string out "};\n";
  close_out out;
  (!nins, !nidx, List.length rows)

(* ---- PTX ---- *)

type pins = { pbase : string; pcls : string; pflags : string list }

let pflag_of path = function
  | "branch" -> "LT_PF_BRANCH"
  | "exit"   -> "LT_PF_EXIT"
  | "uncond" -> "LT_PF_UNCOND"
  | f        -> die path ("unknown ptx flag " ^ f)

let pclass_of path = function
  | "arith" -> "LT_PC_ARITH" | "move"  -> "LT_PC_MOVE"
  | "cvt"   -> "LT_PC_CVT"   | "cmp"   -> "LT_PC_CMP"
  | "sel"   -> "LT_PC_SEL"   | "load"  -> "LT_PC_LOAD"
  | "store" -> "LT_PC_STORE" | "ctrl"  -> "LT_PC_CTRL"
  | "misc"  -> "LT_PC_MISC"
  | c       -> die path ("unknown ptx class " ^ c)

let read_ptx path =
  let pv = ref "" and acc = ref [] in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "format" :: _ -> ()
    | "insn" :: name :: rest ->
      let cls = ref "" and fl = ref [] in
      let rec scan = function
        | [] -> ()
        | "class" :: c :: r -> cls := pclass_of path c; scan r
        | "is" :: r -> List.iter (fun f -> fl := pflag_of path f :: !fl) r
        | a :: _ -> die path ("unexpected token " ^ a)
      in
      scan rest;
      if !cls = "" then die path (name ^ " has no class");
      acc := { pbase = name; pcls = !cls; pflags = List.rev !fl } :: !acc
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  if !pv = "" then die path "no source line; every spec states where it came from";
  (!pv, List.sort (fun a b -> compare a.pbase b.pbase) (List.rev !acc))

let emit_ptx path prov ins =
  let out = open_out_bin path in
  Printf.fprintf out
    "/* Generated from spec/ptx/base.spec by gen/ltgen.ml. Do not edit. */\n/* Go on then, edit it. It will be back next make gen. */\n\n";
  output_string out "#include \"lt_ptx.h\"\n\n";
  output_string out "const lt_pi_t lt_ptx_ins[] = {\n";
  List.iter (fun i ->
    let fl = match i.pflags with [] -> "0u" | l -> String.concat " | " l in
    Printf.fprintf out "    { %-12s %-14s %s },\n"
      ("\"" ^ i.pbase ^ "\",") (i.pcls ^ ",") fl) ins;
  output_string out "};\n\n";
  output_string out
    "const uint32_t lt_ptx_insn =\n    (uint32_t)(sizeof lt_ptx_ins / sizeof lt_ptx_ins[0]);\n\n";
  Printf.fprintf out "const char *const lt_ptx_src = \"%s\";\n" prov;
  close_out out

(* ---- IR vocabulary ---- *)

type irop = { iname : string; iarity : int; icls : string; iflags : string list }

let iclass_of path = function
  | "misc"  -> "LT_IC_MISC"  | "arith" -> "LT_IC_ARITH"
  | "bit"   -> "LT_IC_BIT"   | "move"  -> "LT_IC_MOVE"
  | "cvt"   -> "LT_IC_CVT"   | "cmp"   -> "LT_IC_CMP"
  | "sel"   -> "LT_IC_SEL"   | "mem"   -> "LT_IC_MEM"
  | "ctrl"  -> "LT_IC_CTRL"  | "sync"  -> "LT_IC_SYNC"
  | "lane"  -> "LT_IC_LANE"
  | "exec"  -> "LT_IC_EXEC"  | "atom"  -> "LT_IC_ATOM"
  | c       -> die path ("unknown ir class " ^ c)

let iflag_of path = function
  | "term"   -> "LT_IF_TERM"
  | "mode"   -> "LT_IF_MODE"
  | "label"  -> "LT_IF_LABEL"
  | "imm"    -> "LT_IF_IMM"
  | "sysreg" -> "LT_IF_SYSREG"
  | "rnd"    -> "LT_IF_RND"
  | "sty"    -> "LT_IF_STY"
  | "memord" -> "LT_IF_MEMORD"
  | "sink"   -> "LT_IF_SINK"
  | "uniform" -> "LT_IF_UNIF"
  | "shape"  -> "LT_IF_SHAPE"
  | f        -> die path ("unknown ir flag " ^ f)

let itcls_of path = function
  | "none"  -> "LT_TC_NONE"  | "pred"  -> "LT_TC_PRED"
  | "sint"  -> "LT_TC_SINT"  | "uint"  -> "LT_TC_UINT"
  | "bits"  -> "LT_TC_BITS"  | "float" -> "LT_TC_FLOAT"
  | c       -> die path ("unknown type class " ^ c)

let read_ir path =
  let pv = ref "" and acc = ref [] and tys = ref [] in
  let mds = ref [] and rns = ref [] and srs = ref [] in
  let ods = ref [] and scs = ref [] in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "format" :: _ -> ()
    | "type" :: t :: "bits" :: n :: "class" :: c :: _ ->
      tys := (t, int_of_string n, itcls_of path c) :: !tys
    | "type" :: t :: _ -> die path (t ^ " has no bits or class")
    | "mode" :: m :: _ -> mds := m :: !mds
    | "rnd" :: m :: _ -> rns := m :: !rns
    | "ord" :: m :: _ -> ods := m :: !ods
    | "scp" :: m :: _ -> scs := m :: !scs
    | "sreg" :: r :: _ -> srs := r :: !srs
    | "op" :: name :: rest ->
      let ar = ref (-1) and cls = ref "" and fl = ref [] in
      let rec scan = function
        | [] -> ()
        | "arity" :: a :: r -> ar := int_of_string a; scan r
        | "class" :: c :: r -> cls := iclass_of path c; scan r
        | "is" :: r -> List.iter (fun f -> fl := iflag_of path f :: !fl) r
        | a :: _ -> die path ("unexpected token " ^ a)
      in
      scan rest;
      if !ar < 0 then die path (name ^ " has no arity");
      if !cls = "" then die path (name ^ " has no class");
      acc := { iname = name; iarity = !ar; icls = !cls; iflags = List.rev !fl } :: !acc
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  if !pv = "" then die path "no source line";
  if !tys = [] then die path "no type lines";
  if !mds = [] then die path "no mode lines";
  if !rns = [] then die path "no rnd lines";
  if List.hd (List.rev !rns) <> "rne" then
    die path "rne must be the first rnd";
  if !srs = [] then die path "no sreg lines";
  if !ods = [] then die path "no ord lines";
  if !scs = [] then die path "no scp lines";
  if List.hd (List.rev !ods) <> "weak" then
    die path "weak must be the first ord";
  if List.hd (List.rev !scs) <> "lane" then
    die path "lane must be the first scp";
  (!pv, List.rev !acc, List.rev !tys, List.rev !mds, List.rev !rns,
   List.rev !srs, List.rev !ods, List.rev !scs)

let dotless n = String.map (fun c -> if c = '.' then '_' else c) n

let ircname n = "LT_IR_" ^ String.uppercase_ascii n
let itcname (t, _, _) = "LT_IT_" ^ String.uppercase_ascii t
let imcname m = "LT_CM_" ^ String.uppercase_ascii m
let irmname m = "LT_RM_" ^ String.uppercase_ascii m
let isrname r = "LT_SR_" ^ String.uppercase_ascii (dotless r)
let iodname m = "LT_MO_" ^ String.uppercase_ascii m
let iscname m = "LT_MS_" ^ String.uppercase_ascii m
let wcname c = "LT_W_" ^ String.uppercase_ascii c

let emit_ir hpath cpath prov ops tys mds rns srs ods scs =
  let h = open_out_bin hpath in
  output_string h "/* Generated from spec/ir/ops.spec by gen/ltgen.ml. Do not edit. */\n/* If this is wrong then the spec is wrong. Fix that one. */\n\n";
  output_string h "#ifndef LT_IR_OPS_H\n#define LT_IR_OPS_H\n\ntypedef enum {\n";
  List.iter (fun o -> Printf.fprintf h "    %s,\n" (ircname o.iname)) ops;
  output_string h "    LT_IR_COUNT\n} lt_irop_t;\n\ntypedef enum {\n";
  List.iter (fun t -> Printf.fprintf h "    %s,\n" (itcname t)) tys;
  output_string h "    LT_IT_COUNT\n} lt_itype_t;\n\ntypedef enum {\n";
  List.iter (fun m -> Printf.fprintf h "    %s,\n" (imcname m)) mds;
  output_string h "    LT_CM_COUNT\n} lt_icmp_t;\n\ntypedef enum {\n";
  List.iter (fun m -> Printf.fprintf h "    %s,\n" (irmname m)) rns;
  output_string h "    LT_RM_COUNT\n} lt_irnd_t;\n\ntypedef enum {\n";
  List.iter (fun r -> Printf.fprintf h "    %s,\n" (isrname r)) srs;
  output_string h "    LT_SR_COUNT\n} lt_isreg_t;\n\ntypedef enum {\n";
  List.iter (fun m -> Printf.fprintf h "    %s,\n" (iodname m)) ods;
  output_string h "    LT_MO_COUNT\n} lt_iord_t;\n\ntypedef enum {\n";
  List.iter (fun m -> Printf.fprintf h "    %s,\n" (iscname m)) scs;
  output_string h "    LT_MS_COUNT\n} lt_iscp_t;\n\n#endif\n";
  close_out h;

  let c = open_out_bin cpath in
  output_string c "/* Generated from spec/ir/ops.spec by gen/ltgen.ml. Do not edit. */\n/* Written by something that does not take feedback. */\n\n";
  output_string c "#include \"lt_ir.h\"\n\n";
  output_string c "const lt_iri_t lt_ir_ops[] = {\n";
  List.iter (fun o ->
    let fl = match o.iflags with [] -> "0u" | l -> String.concat " | " l in
    Printf.fprintf c "    { %-11s %uu, %-13s %s },\n"
      ("\"" ^ o.iname ^ "\",") o.iarity (o.icls ^ ",") fl) ops;
  output_string c "};\n\n";
  output_string c "const uint32_t lt_ir_opn =\n    (uint32_t)(sizeof lt_ir_ops / sizeof lt_ir_ops[0]);\n\n";
  output_string c "const lt_iti_t lt_ir_tys[] = {\n";
  List.iter (fun (t, n, cl) ->
    Printf.fprintf c "    { %-8s %2uu, %-13s },\n"
      ("\"" ^ t ^ "\",") n (cl ^ ",")) tys;
  output_string c "};\n\n";
  output_string c "const char *const lt_cm_nm[] = {\n";
  List.iter (fun m -> Printf.fprintf c "    \"%s\",\n" m) mds;
  output_string c "};\n\n";
  output_string c "const char *const lt_rm_nm[] = {\n";
  List.iter (fun m -> Printf.fprintf c "    \"%s\",\n" m) rns;
  output_string c "};\n\n";
  output_string c "const char *const lt_sr_nm[] = {\n";
  List.iter (fun r -> Printf.fprintf c "    \"%s\",\n" r) srs;
  output_string c "};\n\n";
  output_string c "const char *const lt_mo_nm[] = {\n";
  List.iter (fun m -> Printf.fprintf c "    \"%s\",\n" m) ods;
  output_string c "};\n\n";
  output_string c "const char *const lt_ms_nm[] = {\n";
  List.iter (fun m -> Printf.fprintf c "    \"%s\",\n" m) scs;
  output_string c "};\n\n";
  Printf.fprintf c "const char *const lt_ir_src = \"%s\";\n" prov;
  close_out c

(* ---- How a wave holds a matrix ---- *)

type mlay = { ldl : int; leb : int; lcg : int; lcb : int }
type mshape = { mnm : string; mw : int; mm : int; mn : int; mk : int;
                mta : string; mtb : string; mtc : string;
                mla : mlay; mlb : mlay; mld : mlay }

let mmaxrun = 8

let mxcname n = "LT_MX_" ^ String.uppercase_ascii n

let mnum path what a =
  match int_of_string_opt a with
  | Some v when v > 0 && v < 256 -> v
  | _ -> die path (a ^ " is not a " ^ what)

let mzero path a =
  match int_of_string_opt a with
  | Some v when v >= 0 && v < 256 -> v
  | _ -> die path (a ^ " is not a descriptor number")

let mlay_of path = function
  | a :: b :: c :: d :: r ->
    ({ ldl = mnum path "descriptor number" a;
       leb = mnum path "descriptor number" b;
       lcg = mzero path c;
       lcb = mzero path d }, r)
  | _ -> die path "a layout descriptor takes four numbers"

let mtype path tys t =
  if List.exists (fun (x, _, _) -> x = t) tys then t
  else die path ("unknown type " ^ t)

let read_matrix path tys =
  let pv = ref "" and acc = ref [] in
  let nolay = { ldl = 0; leb = 0; lcg = 0; lcb = 0 } in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "format" :: _ -> ()
    | "shape" :: name :: rest ->
      let sh = ref { mnm = name; mw = 0; mm = 0; mn = 0; mk = 0;
                     mta = ""; mtb = ""; mtc = "";
                     mla = nolay; mlb = nolay; mld = nolay } in
      let rec scan = function
        | [] -> ()
        | "w" :: v :: r -> sh := { !sh with mw = mnum path "wave width" v }; scan r
        | "m" :: v :: r -> sh := { !sh with mm = mnum path "dimension" v }; scan r
        | "n" :: v :: r -> sh := { !sh with mn = mnum path "dimension" v }; scan r
        | "k" :: v :: r -> sh := { !sh with mk = mnum path "dimension" v }; scan r
        | "ta" :: v :: r -> sh := { !sh with mta = mtype path tys v }; scan r
        | "tb" :: v :: r -> sh := { !sh with mtb = mtype path tys v }; scan r
        | "tc" :: v :: r -> sh := { !sh with mtc = mtype path tys v }; scan r
        | "a" :: r -> let (l, r) = mlay_of path r in sh := { !sh with mla = l }; scan r
        | "b" :: r -> let (l, r) = mlay_of path r in sh := { !sh with mlb = l }; scan r
        | "d" :: r -> let (l, r) = mlay_of path r in sh := { !sh with mld = l }; scan r
        | a :: _ -> die path ("unexpected token " ^ a)
      in
      scan rest;
      let x = !sh in
      if x.mw = 0 || x.mm = 0 || x.mn = 0 || x.mk = 0 then
        die path (name ^ " has no w, m, n or k");
      if x.mta = "" || x.mtb = "" || x.mtc = "" then
        die path (name ^ " has no ta, tb or tc");
      if x.mla.ldl = 0 || x.mlb.ldl = 0 || x.mld.ldl = 0 then
        die path (name ^ " has no a, b or d descriptor");
      if x.mm * x.mn mod x.mw <> 0 then
        die path (name ^ " does not spread over a whole wave");
      let nd = x.mm * x.mn / x.mw in
      let inp what d dim =
        if d.ldl <> dim then
          die path (name ^ "'s " ^ what ^ " does not spread over that many lanes");
        if d.lcb <> 0 then
          die path (name ^ "'s " ^ what ^ " is not a run of consecutive k");
        if x.mw mod d.ldl <> 0 then
          die path (name ^ "'s " ^ what ^ " does not divide the wave into lane groups");
        if d.lcg = 0 then begin
          if d.leb <> x.mk then
            die path (name ^ "'s " ^ what ^ " replicates and holds only part of k")
        end else begin
          if d.lcg <> d.leb || x.mk mod d.leb <> 0 then
            die path (name ^ "'s " ^ what ^ " is not a run of consecutive k");
          if d.ldl * (x.mk / d.leb) <> x.mw then
            die path (name ^ "'s " ^ what ^ " does not reach every lane once")
        end in
      inp "a" x.mla x.mm;
      inp "b" x.mlb x.mn;
      if x.mld.ldl <> x.mn then
        die path (name ^ "'s d does not spread over n lanes");
      if nd mod x.mld.leb <> 0 || x.mld.lcb * (nd / x.mld.leb) <> x.mm then
        die path (name ^ "'s d does not cover m rows");
      if x.mld.lcg * (x.mw / x.mld.ldl) <> x.mld.lcb then
        die path (name ^ "'s d leaves a gap between its row groups");
      if List.exists (fun y -> y.mnm = name) !acc then
        die path (name ^ " is declared twice");
      acc := x :: !acc
    | w :: _ -> die path ("unexpected directive " ^ w)
    | []     -> ()) (lines path);
  if !pv = "" then die path "no source line";
  if !acc = [] then die path "no shape lines";
  (!pv, List.rev !acc)

let mbits tys t =
  match List.find_opt (fun (x, _, _) -> x = t) tys with
  | Some (_, b, _) -> b
  | None           -> 0

let emit_matrix hpath cpath prov tys shs =
  let h = open_out_bin hpath in
  output_string h "/* Generated from spec/ir/matrix.spec by gen/ltgen.ml. Do not edit. */\n/* If this is wrong then the spec is wrong. Fix that one. */\n\n";
  output_string h "#ifndef LT_IR_MTX_H\n#define LT_IR_MTX_H\n\n";
  Printf.fprintf h "#define LT_MAX_MRUN %du\n\ntypedef enum {\n" mmaxrun;
  List.iter (fun x -> Printf.fprintf h "    %s,\n" (mxcname x.mnm)) shs;
  output_string h "    LT_MX_COUNT\n} lt_mshp_t;\n\n#endif\n";
  close_out h;

  let c = open_out_bin cpath in
  output_string c "/* Generated from spec/ir/matrix.spec by gen/ltgen.ml. Do not edit. */\n/* Written by something that does not take feedback. */\n\n";
  output_string c "#include \"lt_ir.h\"\n\n";
  output_string c "const lt_mtx_t lt_ir_mtx[] = {\n";
  List.iter (fun x ->
    let per m = m / x.mw in
    let bits t = mbits tys t in
    let na = x.mla.leb and nb = x.mlb.leb in
    let nd = per (x.mm * x.mn) in
    let run what n t =
      let w = n * bits t in
      if w > 64 && w mod 64 <> 0 then
        die "spec/ir/matrix.spec" (x.mnm ^ "'s " ^ what ^ " is not a whole number of values long");
      if w > 64 * mmaxrun then
        die "spec/ir/matrix.spec" (x.mnm ^ "'s " ^ what ^ " is a longer run than an operand names") in
    run "a" na x.mta;
    run "b" nb x.mtb;
    if nd * bits x.mtc <> nd * 32 then
      die "spec/ir/matrix.spec" (x.mnm ^ " accumulates at a type that is not one register an element");
    Printf.fprintf c
      "    { %-18s %2uu, %2uu, %2uu, %2uu, %-9s %-9s %-9s %2uu, %2uu, %2uu,\n      { %2uu, %2uu, %2uu, %2uu }, { %2uu, %2uu, %2uu, %2uu }, { %2uu, %2uu, %2uu, %2uu } },\n"
      ("\"" ^ x.mnm ^ "\",") x.mw x.mm x.mn x.mk
      (itcname (x.mta, 0, "") ^ ",") (itcname (x.mtb, 0, "") ^ ",")
      (itcname (x.mtc, 0, "") ^ ",") na nb nd
      x.mla.ldl x.mla.leb x.mla.lcg x.mla.lcb
      x.mlb.ldl x.mlb.leb x.mlb.lcg x.mlb.lcb
      x.mld.ldl x.mld.leb x.mld.lcg x.mld.lcb) shs;
  output_string c "};\n\n";
  output_string c "const uint32_t lt_ir_mtxn =\n    (uint32_t)(sizeof lt_ir_mtx / sizeof lt_ir_mtx[0]);\n\n";
  Printf.fprintf c "const char *const lt_mtx_src = \"%s\";\n" prov;
  close_out c

(* ---- A fragment as a mixed radix map ---- *)

type fterm = { fsrc : int; fsh : int; fw : int; fidx : int; fat : int }
type fshape = { fnm : string; ffw : int; ffm : int; ffn : int; ffk : int;
                ffta : string; fftb : string; fftc : string; ffrw : int;
                ffcw : int;
                fa : fterm list; fb : fterm list; fd : fterm list }

let fmaxt = 8

let fxcname n = "LT_FG_" ^ String.uppercase_ascii n

let fsrc_of path = function
  | "l" -> 0 | "i" -> 1
  | s -> die path ("a term reads l or i, not " ^ s)

let fterms path idx toks =
  let rec go acc = function
    | s :: sh :: w :: at :: r when s = "l" || s = "i" ->
      (match int_of_string_opt sh, int_of_string_opt w, int_of_string_opt at with
       | Some sh, Some w, Some at when w > 0 && w <= 8 && sh < 64 && at < 8 ->
         go ({ fsrc = fsrc_of path s; fsh = sh; fw = w; fidx = idx; fat = at }
             :: acc) r
       | _ -> die path "a term is src sh w at with numbers in range")
    | r -> (List.rev acc, r)
  in go [] toks

let fmap_of path = function
  | _r0 :: rest ->
    let (t0, rest) = fterms path 0 rest in
    (match rest with
     | "/" :: _r1 :: rest -> let (t1, rest) = fterms path 1 rest in (t0 @ t1, rest)
     | _ -> die path "a map is two indices split by a slash")
  | _ -> die path "a map has no first index"

(* every bit place a field of a map claims, so overlaps and gaps are caught *)
let fbits keep terms =
  List.fold_left (fun m t ->
    if keep t then
      List.fold_left (fun m i -> m lor (1 lsl i)) m
        (List.init t.fw (fun k -> t.fat + k))
    else m) 0 terms

let fspan keep pick terms =
  List.fold_left (fun m t ->
    if keep t then
      List.fold_left (fun m i -> m lor (1 lsl i)) m
        (List.init t.fw (fun k -> pick t + k))
    else m) 0 terms

let fcheck path nm what dim terms =
  let (dim0, dim1) = dim in
  let d0 = fbits (fun t -> t.fidx = 0) terms
  and d1 = fbits (fun t -> t.fidx = 1) terms in
  let disjoint keep pick =
    snd (List.fold_left (fun (m, ok) t ->
      if keep t then
        let f = fspan keep pick [t] in ((m lor f), ok && (m land f) = 0)
      else (m, ok)) (0, true) terms) in
  if not (disjoint (fun t -> t.fidx = 0) (fun t -> t.fat)
       && disjoint (fun t -> t.fidx = 1) (fun t -> t.fat)
       && disjoint (fun t -> t.fsrc = 0) (fun t -> t.fsh)
       && disjoint (fun t -> t.fsrc = 1) (fun t -> t.fsh)) then
    die path (nm ^ "'s " ^ what ^ " maps two things to one bit");
  if d0 <> dim0 - 1 then die path (nm ^ "'s " ^ what ^ " does not fill its first index");
  if d1 <> dim1 - 1 then die path (nm ^ "'s " ^ what ^ " does not fill its second index")

let emit_frag hpath cpath prov tys shs =
  let bits t = mbits tys t in
  let h = open_out_bin hpath in
  output_string h "/* Generated from spec/ir/frag.spec by gen/ltgen.ml. Do not edit. */\n/* If this is wrong then the spec is wrong. Fix that one. */\n\n";
  output_string h "#ifndef LT_IR_FRAG_H\n#define LT_IR_FRAG_H\n\n";
  Printf.fprintf h "#define LT_FRAG_MAXT %du\n\ntypedef enum {\n" fmaxt;
  List.iter (fun x -> Printf.fprintf h "    %s,\n" (fxcname x.fnm)) shs;
  output_string h "    LT_FG_COUNT\n} lt_fshp_t;\n\n#endif\n";
  close_out h;

  let c = open_out_bin cpath in
  output_string c "/* Generated from spec/ir/frag.spec by gen/ltgen.ml. Do not edit. */\n/* Written by something that does not take feedback. */\n\n";
  output_string c "#include \"lt_ir.h\"\n\n";
  output_string c "const lt_frag_t lt_ir_frag[] = {\n";
  List.iter (fun x ->
    (* first index of a is m, of b is k, of d is m; second is k, n, n *)
    fcheck "spec/ir/frag.spec" x.fnm "a" (x.ffm, x.ffk) x.fa;
    fcheck "spec/ir/frag.spec" x.fnm "b" (x.ffk, x.ffn) x.fb;
    fcheck "spec/ir/frag.spec" x.fnm "d" (x.ffm, x.ffn) x.fd;
    let cnt m = 1 lsl (List.fold_left (fun s t ->
                  if t.fsrc = 1 then s + t.fw else s) 0 m) in
    let na = cnt x.fa and nb = cnt x.fb and nd = cnt x.fd in
    if na * bits x.ffta > 64 * fmaxt || nb * bits x.fftb > 64 * fmaxt then
      die "spec/ir/frag.spec" (x.fnm ^ " packs a longer run than an operand names");
    if x.ffrw <> 32 && x.ffrw <> 64 then
      die "spec/ir/frag.spec" (x.fnm ^ " has a register width that is not 32 or 64");
    if x.ffcw <> 32 && x.ffcw <> 64 then
      die "spec/ir/frag.spec" (x.fnm ^ " has an accumulator width that is not 32 or 64");
    if x.ffcw < bits x.fftc || x.ffcw mod bits x.fftc <> 0 then
      die "spec/ir/frag.spec" (x.fnm ^ " packs an accumulator element wider than its register");
    if nd mod (x.ffcw / bits x.fftc) <> 0 then
      die "spec/ir/frag.spec" (x.fnm ^ " does not fill a whole accumulator register");
    let emap m =
      let b = Buffer.create 64 in
      Buffer.add_string b (Printf.sprintf "%du, {" (List.length m));
      List.iter (fun t ->
        Buffer.add_string b (Printf.sprintf " { %du, %2du, %du, %du, %du },"
          t.fsrc t.fsh t.fw t.fidx t.fat)) m;
      Buffer.add_string b " }";
      Buffer.contents b in
    Printf.fprintf c
      "    { %-14s %2uu, %2uu, %2uu, %2uu, %-9s %-9s %-9s %2uu, %2uu, %2uu, %2uu, %2uu,\n      { %s },\n      { %s },\n      { %s } },\n"
      ("\"" ^ x.fnm ^ "\",") x.ffw x.ffm x.ffn x.ffk
      ("LT_IT_" ^ String.uppercase_ascii x.ffta ^ ",")
      ("LT_IT_" ^ String.uppercase_ascii x.fftb ^ ",")
      ("LT_IT_" ^ String.uppercase_ascii x.fftc ^ ",")
      x.ffrw x.ffcw na nb nd (emap x.fa) (emap x.fb) (emap x.fd)) shs;
  output_string c "};\n\n";
  output_string c "const uint32_t lt_ir_fragn =\n    (uint32_t)(sizeof lt_ir_frag / sizeof lt_ir_frag[0]);\n\n";
  Printf.fprintf c "const char *const lt_frag_src = \"%s\";\n" prov;
  close_out c

let read_frag path tys =
  let pv = ref "" and acc = ref [] in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "format" :: _ -> ()
    | "shape" :: name :: rest ->
      let sh = ref { fnm = name; ffw = 0; ffm = 0; ffn = 0; ffk = 0;
                     ffta = ""; fftb = ""; fftc = ""; ffrw = 0; ffcw = 0;
                     fa = []; fb = []; fd = [] } in
      let rec scan = function
        | [] -> ()
        | "w" :: v :: r  -> sh := { !sh with ffw = mnum path "wave width" v }; scan r
        | "m" :: v :: r  -> sh := { !sh with ffm = mnum path "dimension" v }; scan r
        | "n" :: v :: r  -> sh := { !sh with ffn = mnum path "dimension" v }; scan r
        | "k" :: v :: r  -> sh := { !sh with ffk = mnum path "dimension" v }; scan r
        | "rw" :: v :: r -> sh := { !sh with ffrw = mnum path "register width" v }; scan r
        | "cw" :: v :: r -> sh := { !sh with ffcw = mnum path "accumulator width" v }; scan r
        | "ta" :: v :: r -> sh := { !sh with ffta = mtype path tys v }; scan r
        | "tb" :: v :: r -> sh := { !sh with fftb = mtype path tys v }; scan r
        | "tc" :: v :: r -> sh := { !sh with fftc = mtype path tys v }; scan r
        | "a" :: r -> let (m, r) = fmap_of path r in sh := { !sh with fa = m }; scan r
        | "b" :: r -> let (m, r) = fmap_of path r in sh := { !sh with fb = m }; scan r
        | "d" :: r -> let (m, r) = fmap_of path r in sh := { !sh with fd = m }; scan r
        | a :: _ -> die path ("unexpected token " ^ a)
      in
      scan rest;
      let x = !sh in
      if x.ffw = 0 || x.ffm = 0 || x.ffn = 0 || x.ffk = 0 || x.ffrw = 0
         || x.ffcw = 0 then
        die path (name ^ " has no w, m, n, k, rw or cw");
      if x.ffta = "" || x.fftb = "" || x.fftc = "" then
        die path (name ^ " has no ta, tb or tc");
      if x.fa = [] || x.fb = [] || x.fd = [] then
        die path (name ^ " has no a, b or d map");
      if List.exists (fun y -> y.fnm = name) !acc then
        die path (name ^ " is declared twice");
      acc := x :: !acc
    | w :: _ -> die path ("unexpected directive " ^ w)
    | []     -> ()) (lines path);
  if !pv = "" then die path "no source line";
  if !acc = [] then die path "no shape lines";
  (!pv, List.rev !acc)

(* ---- Which lane a lane reads ---- *)

type lperm = { pnm : string; pg : int; pw : int; ps : int; pk : int;
               pkp : int; pxp : int; pbnd : string }

let lpcname n = "LT_LP_" ^ String.uppercase_ascii n

let pnum path lo hi a =
  match int_of_string_opt a with
  | Some v when v >= lo && v <= hi -> v
  | _ -> die path (a ^ " is not a permutation number")

let pbnd_of path = function
  | "grp"  -> "LT_LB_GRP"
  | "wrap" -> "LT_LB_WRAP"
  | "wave" -> "LT_LB_WAVE"
  | b      -> die path ("unknown bound " ^ b)

let read_lperm path =
  let pv = ref "" and acc = ref [] in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "format" :: _ -> ()
    | "perm" :: nm :: g :: wd :: sc :: k :: kp :: xp :: bnd :: _ ->
      let x = { pnm = nm; pg = pnum path 1 64 g; pw = pnum path 0 3 wd;
                ps = pnum path (-1) 1 sc; pk = pnum path (-64) 63 k;
                pkp = pnum path (-1) 1 kp; pxp = pnum path 0 1 xp;
                pbnd = pbnd_of path bnd } in
      if x.pg land (x.pg - 1) <> 0 then
        die path (nm ^ "'s group is not a power of two");
      if x.pw <> 0 && (1 lsl x.pw) <> x.pg then
        die path (nm ^ " picks an index that does not span its group");
      if x.pw <> 0 && (x.ps <> 0 || x.pk <> 0 || x.pkp <> 0 || x.pxp <> 0) then
        die path (nm ^ " is a pick and an arithmetic row at once");
      if x.pxp <> 0 && x.pkp <> 0 then
        die path (nm ^ " puts its parameter in two places");
      if List.exists (fun y -> y.pnm = nm) !acc then
        die path (nm ^ " is declared twice");
      acc := x :: !acc
    | "perm" :: nm :: _ -> die path (nm ^ " needs seven numbers and a bound")
    | w :: _ -> die path ("unexpected directive " ^ w)
    | []     -> ()) (lines path);
  if !pv = "" then die path "no source line";
  if !acc = [] then die path "no perm lines";
  (!pv, List.rev !acc)

let emit_lperm hpath cpath prov ps =
  let h = open_out_bin hpath in
  output_string h "/* Generated from spec/ir/lperm.spec by gen/ltgen.ml. Do not edit. */\n/* If this is wrong then the spec is wrong. Fix that one. */\n\n";
  output_string h "#ifndef LT_IR_LPRM_H\n#define LT_IR_LPRM_H\n\ntypedef enum {\n";
  List.iter (fun x -> Printf.fprintf h "    %s,\n" (lpcname x.pnm)) ps;
  output_string h "    LT_LP_COUNT\n} lt_lpid_t;\n\n#endif\n";
  close_out h;
  let c = open_out_bin cpath in
  output_string c "/* Generated from spec/ir/lperm.spec by gen/ltgen.ml. Do not edit. */\n/* Written by something that does not take feedback. */\n\n";
  output_string c "#include \"lt_ir.h\"\n\n";
  output_string c "const lt_lprm_t lt_ir_lprm[] = {\n";
  List.iter (fun x ->
    Printf.fprintf c "    { %-11s %2uu, %uu, %2d, %3d, %2d, %uu, %s },\n"
      ("\"" ^ x.pnm ^ "\",") x.pg x.pw x.ps x.pk x.pkp x.pxp x.pbnd) ps;
  output_string c "};\n\n";
  output_string c "const uint32_t lt_ir_lprmn =\n    (uint32_t)(sizeof lt_ir_lprm / sizeof lt_ir_lprm[0]);\n\n";
  Printf.fprintf c "const char *const lt_lprm_src = \"%s\";\n" prov;
  close_out c

(* ---- What an EVEX disp8 is multiplied by ---- *)

type evtup = { enm : string; ew : int; eb : int; en : int array }

let etcname n = "LT_XT_" ^ String.uppercase_ascii n

let etri path what a =
  match a with
  | "x" -> 2
  | "0" -> 0
  | "1" -> 1
  | _   -> die path (a ^ " is not a " ^ what ^ ", which is 0, 1 or x")

let escale path a =
  match int_of_string_opt a with
  | Some v when v >= 0 && v <= 64 && (v = 0 || v land (v - 1) = 0) -> v
  | _ -> die path (a ^ " is not a power of two scale factor, or nought for NA")

let read_evtup path =
  let pv = ref "" and acc = ref [] in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "format" :: _ -> ()
    | "tup" :: nm :: w0 :: b0 :: a :: b :: c :: _ ->
      let x = { enm = nm; ew = etri path "W bit" w0; eb = etri path "broadcast" b0;
                en = [| escale path a; escale path b; escale path c |] } in
      if List.exists (fun y -> y.enm = nm && y.ew = x.ew && y.eb = x.eb) !acc then
        die path (nm ^ " states the same W and broadcast twice");
      if x.en.(0) = 0 && x.en.(1) = 0 && x.en.(2) = 0 then
        die path (nm ^ " is NA at every vector length, so nothing can encode it");
      acc := x :: !acc
    | "tup" :: nm :: _ -> die path (nm ^ " needs a W, a broadcast and three scale factors")
    | w :: _ -> die path ("unexpected directive " ^ w)
    | []     -> ()) (lines path);
  if !pv = "" then die path "no source line; every format states where it came from";
  if !acc = [] then die path "no tup lines";
  (!pv, List.rev !acc)

let evnames ts =
  List.fold_left (fun acc x -> if List.mem x.enm acc then acc else acc @ [x.enm]) [] ts

let emit_evtup hpath cpath prov ts =
  let nms = evnames ts in
  let h = open_out_bin hpath in
  output_string h "/* Generated from spec/x86/evex.spec by gen/ltgen.ml. Do not edit. */\n/* If this is wrong then the spec is wrong. Fix that one. */\n\n";
  output_string h "#ifndef LT_X86_EVEX_H\n#define LT_X86_EVEX_H\n\n#include <stdint.h>\n\ntypedef enum {\n";
  List.iter (fun n -> Printf.fprintf h "    %s,\n" (etcname n)) nms;
  output_string h "    LT_XT_COUNT\n} lt_xtup_t;\n\n";
  output_string h "typedef struct {\n    const char *name;\n    lt_xtup_t   tup;\n    uint8_t     w;\n    uint8_t     b;\n    uint8_t     n[3];\n} lt_xtupr_t;\n\n";
  output_string h "extern const lt_xtupr_t   lt_x86_tup[];\nextern const uint32_t     lt_x86_tupn;\nextern const char *const  lt_x86_tsrc;\n\n#endif\n";
  close_out h;
  let c = open_out_bin cpath in
  output_string c "/* Generated from spec/x86/evex.spec by gen/ltgen.ml. Do not edit. */\n/* Written by something that does not take feedback. */\n\n";
  output_string c "#include \"x86_evex.h\"\n\n";
  output_string c "const lt_xtupr_t lt_x86_tup[] = {\n";
  List.iter (fun x ->
    Printf.fprintf c "    { %-12s %-16s %uu, %uu, { %2uu, %2uu, %2uu } },\n"
      ("\"" ^ x.enm ^ "\",") (etcname x.enm ^ ",") x.ew x.eb x.en.(0) x.en.(1) x.en.(2)) ts;
  output_string c "};\n\n";
  output_string c "const uint32_t lt_x86_tupn =\n    (uint32_t)(sizeof lt_x86_tup / sizeof lt_x86_tup[0]);\n\n";
  Printf.fprintf c "const char *const lt_x86_tsrc = \"%s\";\n" prov;
  close_out c;
  (List.length nms, List.length ts)

(* ---- What a DPP control code and an SDWA select mean ---- *)

type dppr = { dfld : string; dlo : int; dhi : int; dprm : string; dsub : int;
              dtlo : string; dthi : string }
type selr = { snm : string; scd : int; soff : int; swid : int }
type dstr = { unm : string; ucd : int }

let onum path what lo hi a =
  match int_of_string_opt a with
  | Some v when v >= lo && v <= hi -> v
  | _ -> die path (a ^ " is not a " ^ what)

let ospan path tgts rg =
  if rg = "" then ("0u", "255u")
  else begin
    let (l, h) = range path rg in
    let last = match List.rev tgts with
      | t :: _ -> t.tname
      | []     -> die path "no targets to range over" in
    let h = if h = "" then last else h in
    let e n = match idx_of tgts n with
      | Some _ -> cname n
      | None   -> die path ("unknown target " ^ n) in
    (e l, e h)
  end

let read_opmod path tgts fids pnms =
  let pv = ref "" and ds = ref [] and ss = ref [] and us = ref [] in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "format" :: _ -> ()
    | "dpp" :: f :: lo :: hi :: pm :: sub :: rest ->
      if fid_of fids f = None then die path (f ^ " is not a field of spec/gcn");
      if not (List.mem pm pnms) then
        die path (pm ^ " is not a perm in spec/ir/lperm.spec");
      let l = onum path "control code" 0 0xFFFFFF lo in
      let h = onum path "control code" 0 0xFFFFFF hi in
      let sb = onum path "control code" 0 0xFFFFFF sub in
      if h < l then die path (lo ^ " is above " ^ hi);
      if sb > l then die path (sub ^ " is above the range it biases");
      let sp = span_of path rest in
      let (tl, th) = ospan path tgts
                       (if sp.slo = "" then "" else sp.slo ^ ".." ^ sp.shi) in
      ds := { dfld = f; dlo = l; dhi = h; dprm = pm; dsub = sb;
              dtlo = tl; dthi = th } :: !ds
    | "sel" :: nm :: cd :: off :: wd :: _ ->
      let w' = onum path "width" 1 32 wd in
      let o = onum path "offset" 0 31 off in
      if o + w' > 32 then die path (nm ^ " reaches past a register");
      ss := { snm = nm; scd = onum path "select code" 0 7 cd;
              soff = o; swid = w' } :: !ss
    | "dstu" :: nm :: cd :: _ ->
      us := { unm = nm; ucd = onum path "policy code" 0 3 cd } :: !us
    | w :: _ -> die path ("unexpected directive " ^ w)
    | []     -> ()) (lines path);
  if !pv = "" then die path "no source line";
  if !ds = [] || !ss = [] || !us = [] then die path "no dpp, sel or dstu lines";
  (!pv, List.rev !ds, List.rev !ss, List.rev !us)

let emit_opmod hpath cpath prov ds ss us =
  let h = open_out_bin hpath in
  output_string h "/* Generated from spec/gcn/opmod.spec by gen/ltgen.ml. Do not edit. */\n/* The spec is upstairs. */\n\n";
  output_string h "#ifndef LT_GCN_OPMOD_H\n#define LT_GCN_OPMOD_H\n\ntypedef enum {\n";
  List.iter (fun x -> Printf.fprintf h "    %s = %uu,\n"
    ("LT_GD_" ^ String.uppercase_ascii x.unm) x.ucd) us;
  output_string h "    LT_GD_COUNT\n} lt_gdstu_t;\n\n#endif\n";
  close_out h;
  let c = open_out_bin cpath in
  output_string c "/* Generated from spec/gcn/opmod.spec by gen/ltgen.ml. Do not edit. */\n/* Written by something that does not take feedback. */\n\n";
  output_string c "#include \"lt_gcn.h\"\n\n";
  output_string c "const lt_gdpp_t lt_gcn_dpp[] = {\n";
  List.iter (fun x ->
    Printf.fprintf c "    { %-16s 0x%06Xu, 0x%06Xu, 0x%06Xu, %-14s %-15s %s },\n"
      (fcname x.dfld ^ ",") x.dlo x.dhi x.dsub (lpcname x.dprm ^ ",")
      (x.dtlo ^ ",") x.dthi) ds;
  output_string c "};\n\n";
  output_string c "const uint32_t lt_gcn_dppn =\n    (uint32_t)(sizeof lt_gcn_dpp / sizeof lt_gcn_dpp[0]);\n\n";
  output_string c "const lt_gsel_t lt_gcn_sel[] = {\n";
  List.iter (fun x ->
    Printf.fprintf c "    { %-10s %uu, %2uu, %2uu },\n"
      ("\"" ^ x.snm ^ "\",") x.scd x.soff x.swid) ss;
  output_string c "};\n\n";
  output_string c "const uint32_t lt_gcn_seln =\n    (uint32_t)(sizeof lt_gcn_sel / sizeof lt_gcn_sel[0]);\n\n";
  Printf.fprintf c "const char *const lt_gcn_dsrc = \"%s\";\n" prov;
  close_out c

(* ---- Guest names for the two memory ladders ---- *)

type macc = { man : string; mao : string; mac : string; mal : string;
              mas : string; masp : span }

let maspace path = function
  | "global" -> "LT_MA_GLOBAL"
  | "shared" -> "LT_MA_SHARED"
  | "local"  -> "LT_MA_LOCAL"
  | a        -> die path (a ^ " is not an address space")

let mafield path w =
  if w = "any" then "LT_MA_ANY"
  else match int_of_string_opt w with
    | Some v when v >= 0 && v <= 254 -> string_of_int v ^ "u"
    | _ -> die path (w ^ " is not a field value")

let read_memmap path tgts ods scs =
  let pv = ref "" and os = ref [] and ss = ref [] and fd = ref "" in
  let fs = ref "" and as_ = ref [] in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "format" :: _ -> ()
    | "acc" :: a :: o :: sc :: io :: isc :: rest ->
      if tgts = [] then die path "acc rows need a target list";
      if not (List.mem io ods) then die path (io ^ " is not an ord in spec/ir/ops.spec");
      if not (List.mem isc scs) then die path (isc ^ " is not a scp in spec/ir/ops.spec");
      ignore (maspace path a); ignore (mafield path o); ignore (mafield path sc);
      let sp = span_of path rest in
      if sp.slo = "" && sp.shi = "" then die path (a ^ " " ^ o ^ " has no target range");
      if List.exists (fun r -> r.man = a && r.mao = o && r.mac = sc && r.masp = sp) !as_
      then die path (a ^ " " ^ o ^ " " ^ sc ^ " is given twice for the same targets");
      as_ := { man = a; mao = o; mac = sc; mal = io; mas = isc; masp = sp } :: !as_
    | "ord" :: g :: i :: _ ->
      if not (List.mem i ods) then die path (i ^ " is not an ord in spec/ir/ops.spec");
      os := (g, i) :: !os
    | "scp" :: g :: i :: _ ->
      if not (List.mem i scs) then die path (i ^ " is not a scp in spec/ir/ops.spec");
      ss := (g, i) :: !ss
    | "fdflt" :: i :: sc :: _ ->
      if not (List.mem i ods) then die path (i ^ " is not an ord in spec/ir/ops.spec");
      if not (List.mem sc scs) then die path (sc ^ " is not a scp in spec/ir/ops.spec");
      fd := i; fs := sc
    | "fdflt" :: _ -> die path "fdflt wants an ordering and a scope"
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  if !pv = "" then die path "no source line";
  if !fd = "" then die path "no fdflt line";
  (!pv, List.rev !os, List.rev !ss, !fd, !fs, List.rev !as_)

let emit_memmap cpath guest tpfx tgts prov os ss fd fs accs =
  let c = open_out_bin cpath in
  Printf.fprintf c
    "/* Generated from spec/%s/mem.spec by gen/ltgen.ml. Do not edit. */\n" guest;
  output_string c "/* If this is wrong then the spec is wrong. Fix that one. */\n\n";
  output_string c "#include \"lt_ir.h\"\n";
  if accs <> [] then
    Printf.fprintf c "#include \"%s_tgt.h\"\n" guest;
  output_string c "\n";
  Printf.fprintf c "const lt_mmap_t lt_%s_mord[] = {\n" guest;
  List.iter (fun (g, i) ->
    Printf.fprintf c "    { \"%s\", (uint8_t)%s },\n" g (iodname i)) os;
  output_string c "};\n\n";
  Printf.fprintf c "const uint32_t lt_%s_mordn =\n" guest;
  Printf.fprintf c "    (uint32_t)(sizeof lt_%s_mord / sizeof lt_%s_mord[0]);\n\n"
    guest guest;
  Printf.fprintf c "const lt_mmap_t lt_%s_mscp[] = {\n" guest;
  List.iter (fun (g, i) ->
    Printf.fprintf c "    { \"%s\", (uint8_t)%s },\n" g (iscname i)) ss;
  output_string c "};\n\n";
  Printf.fprintf c "const uint32_t lt_%s_mscpn =\n" guest;
  Printf.fprintf c "    (uint32_t)(sizeof lt_%s_mscp / sizeof lt_%s_mscp[0]);\n\n"
    guest guest;
  Printf.fprintf c "const uint8_t lt_%s_mfd = (uint8_t)%s;\n" guest (iodname fd);
  Printf.fprintf c "const uint8_t lt_%s_mfs = (uint8_t)%s;\n\n" guest (iscname fs);
  if accs <> [] then begin
  let last = match List.rev tgts with t :: _ -> t.tname | [] -> "" in
  Printf.fprintf c "const lt_macc_t lt_%s_acc[] = {\n" guest;
  List.iter (fun r ->
    let e n = tpfx ^ String.uppercase_ascii n in
    let lo = if r.masp.slo = "" then (List.hd tgts).tname else r.masp.slo in
    let hi = if r.masp.shi = "" then last else r.masp.shi in
    if idx_of tgts lo = None then die cpath ("unknown target " ^ lo);
    if idx_of tgts hi = None then die cpath ("unknown target " ^ hi);
    Printf.fprintf c "    { %-14s %-10s %-10s %-12s %-12s %-14s %s },\n"
      (maspace cpath r.man ^ ",") (mafield cpath r.mao ^ ",")
      (mafield cpath r.mac ^ ",") (e lo ^ ",") (e hi ^ ",")
      (iodname r.mal ^ ",") (iscname r.mas)) accs;
  output_string c "};\n\n";
  Printf.fprintf c "const uint32_t lt_%s_accn =\n" guest;
  Printf.fprintf c "    (uint32_t)(sizeof lt_%s_acc / sizeof lt_%s_acc[0]);\n\n"
    guest guest end;
  Printf.fprintf c "const char *const lt_%s_msrc = \"%s\";\n" guest prov;
  close_out c

(* ---- What an AMDGCN wait or cache instruction is worth ---- *)

type gmem = { gmn : string; gmb : string; gmo : string; gms : string;
              gmsp : span }

let gmbits path = function
  | "any"    -> "LT_GM_ANY"
  | "none"   -> "LT_GM_NONE"
  | "sc0"    -> "LT_GM_SC0"
  | "sc1"    -> "LT_GM_SC1"
  | "sc0sc1" -> "LT_GM_BOTH"
  | "glc"    -> "LT_GM_GLC"
  | "dlc"    -> "LT_GM_DLC"
  | "glcdlc" -> "LT_GM_GD"
  | "cu"     -> "LT_GM_CU"
  | "se"     -> "LT_GM_SE"
  | "dev"    -> "LT_GM_DEV"
  | "sys"    -> "LT_GM_SYS"
  | b        -> die path (b ^ " is not a cache bit pattern")

let gakind path = function
  | "load"  -> "LT_GK_LOAD"
  | "store" -> "LT_GK_STORE"
  | "atom"  -> "LT_GK_ATOM"
  | k       -> die path (k ^ " is not an access kind")

let gaspace path = function
  | "vmem" -> "LT_GA_VMEM"
  | "lds"  -> "LT_GA_LDS"
  | a      -> die path (a ^ " is not an address space")

type gacc = { gak : string; gaa : string; gab : string; gao : string;
              gas : string; gasp : span }

let read_gcnmem path ods scs =
  let pv = ref "" and rs = ref [] and as_ = ref [] in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "format" :: _ -> ()
    | "acc" :: k :: a :: b :: o :: sc :: rest ->
      if not (List.mem o ods) then die path (o ^ " is not an ord in spec/ir/ops.spec");
      if not (List.mem sc scs) then die path (sc ^ " is not a scp in spec/ir/ops.spec");
      ignore (gakind path k); ignore (gaspace path a); ignore (gmbits path b);
      let sp = span_of path rest in
      if sp.slo = "" && sp.shi = "" then die path (k ^ " " ^ a ^ " has no target range");
      if List.exists (fun r -> r.gak = k && r.gaa = a && r.gab = b && r.gasp = sp) !as_
      then die path (k ^ " " ^ a ^ " " ^ b ^ " is given twice for the same targets");
      as_ := { gak = k; gaa = a; gab = b; gao = o; gas = sc; gasp = sp } :: !as_
    | "mem" :: n :: b :: o :: sc :: rest ->
      if not (List.mem o ods) then die path (o ^ " is not an ord in spec/ir/ops.spec");
      if not (List.mem sc scs) then die path (sc ^ " is not a scp in spec/ir/ops.spec");
      ignore (gmbits path b);
      let sp = span_of path rest in
      if sp.slo = "" && sp.shi = "" then die path (n ^ " has no target range");
      if List.exists (fun r -> r.gmn = n && r.gmb = b && r.gmsp = sp) !rs then
        die path (n ^ " " ^ b ^ " is given twice for the same targets");
      rs := { gmn = n; gmb = b; gmo = o; gms = sc; gmsp = sp } :: !rs
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  if !pv = "" then die path "no source line";
  if !rs = [] then die path "no mem lines";
  if !as_ = [] then die path "no acc lines";
  (!pv, List.rev !rs, List.rev !as_)

let emit_gcnmem cpath tgts prov rs accs =
  let c = open_out_bin cpath in
  output_string c
    "/* Generated from spec/gcn/mem.spec by gen/ltgen.ml. Do not edit. */\n";
  output_string c "/* If this is wrong then the spec is wrong. Fix that one. */\n\n";
  output_string c "#include \"lt_gcn.h\"\n\n";
  output_string c "const lt_gmem_t lt_gcn_mem[] = {\n";
  let last = match List.rev tgts with t :: _ -> t.tname | [] -> "" in
  List.iter (fun r ->
    let lo = if r.gmsp.slo = "" then List.hd tgts else
        { tname = r.gmsp.slo; tnote = "" } in
    let hi = if r.gmsp.shi = "" then { tname = last; tnote = "" } else
        { tname = r.gmsp.shi; tnote = "" } in
    Printf.fprintf c "    { %-26s %-14s %-14s %-12s %-13s %s },\n"
      ("\"" ^ r.gmn ^ "\",") (cname lo.tname ^ ",") (cname hi.tname ^ ",")
      (gmbits "spec/gcn/mem.spec" r.gmb ^ ",")
      (iodname r.gmo ^ ",") (iscname r.gms)) rs;
  output_string c "};\n\n";
  output_string c "const uint32_t lt_gcn_memn =\n    (uint32_t)(sizeof lt_gcn_mem / sizeof lt_gcn_mem[0]);\n\n";
  output_string c "const lt_gacc_t lt_gcn_acc[] = {\n";
  List.iter (fun r ->
    let lo = if r.gasp.slo = "" then (List.hd tgts).tname else r.gasp.slo in
    let hi = if r.gasp.shi = "" then last else r.gasp.shi in
    Printf.fprintf c "    { %-12s %-12s %-14s %-14s %-12s %-13s %s },\n"
      (gakind "spec/gcn/mem.spec" r.gak ^ ",")
      (gaspace "spec/gcn/mem.spec" r.gaa ^ ",")
      (cname lo ^ ",") (cname hi ^ ",")
      (gmbits "spec/gcn/mem.spec" r.gab ^ ",")
      (iodname r.gao ^ ",") (iscname r.gas)) accs;
  output_string c "};\n\n";
  output_string c "const uint32_t lt_gcn_accn =\n    (uint32_t)(sizeof lt_gcn_acc / sizeof lt_gcn_acc[0]);\n\n";
  Printf.fprintf c "const char *const lt_gcn_msrc = \"%s\";\n" prov;
  close_out c

(* ---- What the NVIDIA host can put in an access's strength field ---- *)

let read_nvacc path ods scs =
  let pv = ref "" and rs = ref [] and dfo = ref "" and dfs = ref "" in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "format" :: _ -> ()
    | "acc" :: o :: s :: v :: _ ->
      if not (List.mem o ods) then die path (o ^ " is not an ord in spec/ir/ops.spec");
      if s <> "any" && not (List.mem s scs) then
        die path (s ^ " is not a scp in spec/ir/ops.spec");
      let n = int_of_string v in
      if n < 0 || n > 15 then die path (v ^ " does not fit the four bit field");
      if List.exists (fun (o2, s2, _) -> o2 = o && s2 = s) !rs then
        die path (o ^ " " ^ s ^ " is given twice");
      rs := (o, s, n) :: !rs
    | "adflt" :: o :: s :: _ ->
      if not (List.mem o ods) then die path (o ^ " is not an ord in spec/ir/ops.spec");
      if not (List.mem s scs) then die path (s ^ " is not a scp in spec/ir/ops.spec");
      dfo := o; dfs := s
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  if !pv = "" then die path "no source line";
  if !dfo = "" then die path "no adflt line";
  let rs = List.rev !rs in
  if not (List.exists (fun (o, s, _) -> o = !dfo && (s = !dfs || s = "any")) rs) then
    die path "adflt names a pair no acc line encodes";
  (!pv, rs, !dfo, !dfs)

let emit_nvacc cpath prov rs dfo dfs =
  let c = open_out_bin cpath in
  Printf.fprintf c
    "/* Generated from spec/nv/mem.spec by gen/ltgen.ml. Do not edit. */
";
  output_string c "/* If this is wrong then the spec is wrong. Fix that one. */

";
  output_string c "#include \"lt_nv.h\"

";
  output_string c "const lt_nvac_t lt_nv_acc[] = {
";
  List.iter (fun (o, s, v) ->
    Printf.fprintf c "    { (uint8_t)%s, %s, 0x%xu },
" (iodname o)
      (if s = "any" then "LT_NV_ANYSCP" else "(uint8_t)" ^ iscname s) v) rs;
  output_string c "};

";
  output_string c "const uint32_t lt_nv_accn =
";
  output_string c "    (uint32_t)(sizeof lt_nv_acc / sizeof lt_nv_acc[0]);

";
  Printf.fprintf c "const uint8_t lt_nv_adfo = (uint8_t)%s;
" (iodname dfo);
  Printf.fprintf c "const uint8_t lt_nv_adfs = (uint8_t)%s;
" (iscname dfs);
  Printf.fprintf c "const char *const lt_nv_acsrc = \"%s\";
" prov;
  close_out c

(* ---- Litmus tests ---- *)

type mop  = { mth : int; mkind : string; mloc : string; mreg : string;
              mval : int; mord : string; mscp : string }
type mcnd = { cth : int; creg : string; cval : int }
type mtst = { tnm : string; tplc : string list; tlocs : (string * string) list;
              tini : (string * int) list; tops : mop list; tcnd : mcnd list }

let mthno path s =
  if String.length s < 2 || s.[0] <> 'p' then die path (s ^ " is not a thread");
  int_of_string (String.sub s 1 (String.length s - 1))

let read_litmus path ods scs =
  let pv = ref "" and nm = ref "" and plc = ref [] in
  let locs = ref [] and ini = ref [] and ops = ref [] and cnd = ref [] in
  let strip c s =
    let n = String.length s in
    if n > 0 && s.[n - 1] = c then String.sub s 0 (n - 1) else s in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "format" :: _ -> ()
    | "space" :: _ :: _ | "place" :: _ :: _ :: [] -> ()
    | "model" :: _ -> ()
    | "test" :: t :: _ -> nm := t
    | "place" :: r -> plc := r
    | "loc" :: l :: sp :: _ -> locs := (l, sp) :: !locs
    | "init" :: l :: v :: _ -> ini := (l, int_of_string v) :: !ini
    | "exists" :: r ->
      let rec scan = function
        | a :: "=" :: v :: rest ->
          (match String.index_opt a ':' with
           | None -> die path (a ^ " is not thread:register")
           | Some i ->
             cnd := { cth = mthno path (String.sub a 0 i);
                      creg = String.sub a (i + 1) (String.length a - i - 1);
                      cval = int_of_string v } :: !cnd);
          (match rest with [] -> () | "and" :: r -> scan r
           | x :: _ -> die path ("only and joins a condition, not " ^ x))
        | [] -> ()
        | x :: _ -> die path ("cannot read condition at " ^ x) in
      scan r
    | th :: "rmw" :: op :: d :: l :: v :: o :: sc :: _
      when String.length th > 1 && th.[0] = 'p' ->
      if op <> "add" && op <> "exch" then
        die path (op ^ " is not an rmw operation");
      if not (List.mem o ods) then die path (o ^ " is not an ord in spec/ir/ops.spec");
      if not (List.mem sc scs) then die path (sc ^ " is not a scp in spec/ir/ops.spec");
      ops := { mth = mthno path th; mkind = "rmw" ^ op;
               mloc = strip ',' l; mreg = strip ',' d;
               mval = int_of_string v; mord = o; mscp = sc } :: !ops
    | th :: k :: a :: b :: o :: sc :: _ when String.length th > 1 && th.[0] = 'p' ->
      if not (List.mem o ods) then die path (o ^ " is not an ord in spec/ir/ops.spec");
      if not (List.mem sc scs) then die path (sc ^ " is not a scp in spec/ir/ops.spec");
      let a = strip ',' a in
      let isreg t = String.length t > 1 && t.[0] = 'r'
                    && (match int_of_string_opt (String.sub t 1 (String.length t - 1)) with
                        | Some _ -> true | None -> false) in
      let (l, r, v) = match k with
        | "st" -> if isreg b then (a, b, 0) else (a, "", int_of_string b)
        | "ld" -> (b, a, 0)
        | _    -> die path ("unknown litmus operation " ^ k) in
      ops := { mth = mthno path th; mkind = k; mloc = l; mreg = r;
               mval = v; mord = o; mscp = sc } :: !ops
    | th :: "fence" :: o :: sc :: _ when String.length th > 1 && th.[0] = 'p' ->
      if not (List.mem o ods) then die path (o ^ " is not an ord in spec/ir/ops.spec");
      if not (List.mem sc scs) then die path (sc ^ " is not a scp in spec/ir/ops.spec");
      ops := { mth = mthno path th; mkind = "fence"; mloc = ""; mreg = "";
               mval = 0; mord = o; mscp = sc } :: !ops
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  if !pv = "" then die path "no source line";
  if !nm = "" then die path "no test line";
  if !plc = [] then die path "no place line";
  if !ops = [] then die path "the test has no operations";
  if !cnd = [] then die path "the test has no condition";
  { tnm = !nm; tplc = !plc; tlocs = List.rev !locs; tini = List.rev !ini;
    tops = List.rev !ops; tcnd = List.rev !cnd }

let mkind_of path = function
  | "ld" -> "LT_MK_LD" | "st" -> "LT_MK_ST" | "fence" -> "LT_MK_FENCE"
  | "rmwadd" -> "LT_MK_RMWADD" | "rmwexch" -> "LT_MK_RMWXCH"
  | k -> die path ("unknown litmus operation " ^ k)

let mplc_of path = function
  | "samewave" -> 1 | "samegroup" -> 2 | "crossgroup" -> 4
  | p -> die path ("unknown placement " ^ p)

let emit_litmus hpath cpath prov ts =
  let regs t =
    let seen = ref [] in
    List.iter (fun o ->
      if o.mreg <> "" && not (List.mem (o.mth, o.mreg) !seen) then
        seen := (o.mth, o.mreg) :: !seen) t.tops;
    List.iter (fun c ->
      if not (List.mem (c.cth, c.creg) !seen) then
        seen := (c.cth, c.creg) :: !seen) t.tcnd;
    List.rev !seen in
  let idx l x = let rec go i = function
      | [] -> -1 | y :: r -> if y = x then i else go (i + 1) r in go 0 l in
  let h = open_out_bin hpath in
  output_string h "/* Generated from the litmus tests in spec/mm by gen/ltgen.ml. Do not edit. */\n";
  output_string h "/* If this is wrong then the spec is wrong. Fix that one. */\n\n";
  output_string h "#ifndef LT_LM_TEST_H\n#define LT_LM_TEST_H\n\n";
  output_string h "typedef enum {\n    LT_MK_LD,\n    LT_MK_ST,\n    LT_MK_FENCE,\n    LT_MK_RMWADD,\n    LT_MK_RMWXCH,\n    LT_MK_COUNT\n} lt_mkind_t;\n\n";
  output_string h "#define LT_MP_SAMEWAVE   1u\n#define LT_MP_SAMEGROUP  2u\n#define LT_MP_CROSSGROUP 4u\n\n";
  Printf.fprintf h "#define LT_LM_NTEST %d\n\n#endif\n" (List.length ts);
  close_out h;
  let c = open_out_bin cpath in
  output_string c "/* Generated from the litmus tests in spec/mm by gen/ltgen.ml. Do not edit. */\n";
  output_string c "/* If this is wrong then the spec is wrong. Fix that one. */\n\n";
  output_string c "#include \"lt_mm.h\"\n\n";
  let nl = ref 0 and nr = ref 0 and no = ref 0 and nc = ref 0 and ni = ref 0 in
  output_string c "const lt_mloc_t lt_lm_loc[] = {\n";
  List.iter (fun t -> List.iter (fun (l, sp) ->
    Printf.fprintf c "    { \"%s\", %s },\n" l
      (if sp = "shared" then "1u" else "0u"); incr nl) t.tlocs) ts;
  output_string c "};\n\nconst lt_mreg_t lt_lm_reg[] = {\n";
  List.iter (fun t -> List.iter (fun (th, r) ->
    Printf.fprintf c "    { \"%s\", %du },\n" r th; incr nr) (regs t)) ts;
  output_string c "};\n\nconst lt_mini_t lt_lm_ini[] = {\n";
  List.iter (fun t -> List.iter (fun (l, v) ->
    Printf.fprintf c "    { %du, %d },\n" (idx (List.map fst t.tlocs) l) v;
    incr ni) t.tini) ts;
  output_string c "};\n\nconst lt_mop_t lt_lm_op[] = {\n";
  List.iter (fun t ->
    let rl = regs t and ll = List.map fst t.tlocs in
    List.iter (fun o ->
      Printf.fprintf c "    { %du, %-11s %3d, %3d, %-13s %-13s %d },\n"
        o.mth (mkind_of "spec/mm" o.mkind ^ ",")
        (if o.mloc = "" then -1 else idx ll o.mloc)
        (if o.mreg = "" then -1 else idx rl (o.mth, o.mreg))
        ("LT_MO_" ^ String.uppercase_ascii o.mord ^ ",")
        ("LT_MS_" ^ String.uppercase_ascii o.mscp ^ ",") o.mval;
      incr no) t.tops) ts;
  output_string c "};\n\nconst lt_mcnd_t lt_lm_cnd[] = {\n";
  List.iter (fun t ->
    let rl = regs t in
    List.iter (fun cd ->
      Printf.fprintf c "    { %du, %d },\n" (idx rl (cd.cth, cd.creg)) cd.cval;
      incr nc) t.tcnd) ts;
  output_string c "};\n\nconst lt_mtst_t lt_lm_test[] = {\n";
  let ol = ref 0 and orr = ref 0 and oo = ref 0 and oc = ref 0 and oi = ref 0 in
  List.iter (fun t ->
    let rl = regs t in
    let nth = List.fold_left (fun a o -> if o.mth + 1 > a then o.mth + 1 else a)
                0 t.tops in
    let pm = List.fold_left (fun a p -> a lor mplc_of "spec/mm" p) 0 t.tplc in
    Printf.fprintf c
      "    { \"%s\", %du, %du, %du, %du, %du, %du, %du, %du, %du, %du, %du, %du },\n"
      t.tnm pm nth !ol (List.length t.tlocs) !orr (List.length rl)
      !oi (List.length t.tini) !oo (List.length t.tops)
      !oc (List.length t.tcnd);
    ol := !ol + List.length t.tlocs; orr := !orr + List.length rl;
    oi := !oi + List.length t.tini; oo := !oo + List.length t.tops;
    oc := !oc + List.length t.tcnd) ts;
  output_string c "};\n\n";
  Printf.fprintf c "const uint32_t lt_lm_ntest = %du;\n" (List.length ts);
  Printf.fprintf c "const char *const lt_lm_src = \"%s\";\n" prov;
  close_out c;
  (!nl, !nr, !no, !nc, !ni)

(* ---- Lowering ---- *)

type lstep = { sop : string; sargs : string list; smode : string;
               sty : string }
type lrule = { lbase : string; lty : string; lity : string; lmod : string;
               lsteps : lstep list; lwhy : string; llo : string; lhi : string;
               lwf : string; lwo : string; lwv : int; lfmt : bool }
type lcls = { cmd : string; crg : string;
              cwf : string; cwo : string; cwv : int }

let ltype_of = function
  | "any"   -> Some "LT_LT_ANY"
  | "int"   -> Some "LT_LT_INT"
  | "float" -> Some "LT_LT_FLOAT"
  | _       -> None

let isnum s =
  s <> "" && String.for_all (fun c -> c >= '0' && c <= '9') s

let larg_of path fcn fids a =
  let idx c = Char.code c - Char.code '0' in
  let n = String.length a in
  let tail k = String.sub a k (n - k) in
  if isnum a then begin
    let v = try int_of_string a with _ -> die path ("bad literal " ^ a) in
    if v > 64 then die path ("literal " ^ a ^ " is out of range");
    "LT_LA_LIT - " ^ string_of_int v
  end
  else if a = "%t" then "LT_LA_TEMP"
  else if a = "%u" then "LT_LA_TMP2"
  else if a = "%m" then "LT_LA_MASK"
  else if a = "%xm" then "LT_LA_XM"
  else if a = "%vcc" then "LT_LA_VCC"
  else if a = "%scc" then "LT_LA_SCC"
  else if a = "%base" then "LT_LA_BASE"
  else if a = "%off" then "LT_LA_OFF"
  else if a = "%off0" then "LT_LA_OFF0"
  else if a = "%off1" then "LT_LA_OFF1"
  else if n = 2 && a.[0] = '%' && a.[1] >= '0' && a.[1] <= '7'
  then string_of_int (idx a.[1])
  else if n = 7 && a.[0] = '%' && a.[1] >= '0' && a.[1] <= '7' && tail 2 = ".base"
  then string_of_int (8 + idx a.[1])
  else if n = 6 && a.[0] = '%' && a.[1] >= '0' && a.[1] <= '7' && tail 2 = ".off"
  then string_of_int (16 + idx a.[1])
  else if n = 6 && a.[0] = '%' && a.[1] >= '0' && a.[1] <= '7' && tail 2 = ".arg"
  then string_of_int (24 + idx a.[1])
  else if n = 7 && a.[0] = '%' && a.[1] >= '0' && a.[1] <= '7' && tail 2 = ".lo16"
  then "LT_LA_LSLOT + " ^ string_of_int (idx a.[1])
  else if n = 7 && a.[0] = '%' && a.[1] >= '0' && a.[1] <= '7' && tail 2 = ".hi16"
  then "LT_LA_HSLOT + " ^ string_of_int (idx a.[1])
  else if n > 6 && a.[0] = '%' && String.sub a (n - 5) 5 = ".hi16" then
    (match fid_of fids (String.sub a 1 (n - 6)) with
     | Some _ -> "LT_LA_UFLD + " ^ fcn (String.sub a 1 (n - 6))
     | None   -> die path ("bad operand reference " ^ a))
  else if n > 6 && a.[0] = '%' && String.sub a (n - 5) 5 = ".lo16" then
    (match fid_of fids (String.sub a 1 (n - 6)) with
     | Some _ -> "LT_LA_LFLD + " ^ fcn (String.sub a 1 (n - 6))
     | None   -> die path ("bad operand reference " ^ a))
  else if n > 4 && a.[0] = '%' && String.sub a (n - 3) 3 = ".lo" then
    (match fid_of fids (String.sub a 1 (n - 4)) with
     | Some _ -> "LT_LA_NFLD + " ^ fcn (String.sub a 1 (n - 4))
     | None   -> die path ("bad operand reference " ^ a))
  else if a.[0] = '%' && String.contains a '.'
          && (let d = String.rindex a '.' in
              d + 2 < n && a.[d + 1] = 'h'
              && (match int_of_string_opt (String.sub a (d + 2) (n - d - 2)) with
                  | Some k -> k >= 2 && k <= 15 | None -> false)) then
    (let d = String.rindex a '.' in
     let k = int_of_string (String.sub a (d + 2) (n - d - 2)) in
     match fid_of fids (String.sub a 1 (d - 1)) with
     | Some _ -> Printf.sprintf "LT_LA_WFLD + (%d << 9) + %s" k (fcn (String.sub a 1 (d - 1)))
     | None   -> die path ("bad operand reference " ^ a))
  else if n > 4 && a.[0] = '%' && String.sub a (n - 3) 3 = ".hi" then
    (match fid_of fids (String.sub a 1 (n - 4)) with
     | Some _ -> "LT_LA_HFLD + " ^ fcn (String.sub a 1 (n - 4))
     | None   -> die path ("bad operand reference " ^ a))
  else if n > 3 && a.[0] = '%' && String.sub a (n - 2) 2 = ".s" then
    (match fid_of fids (String.sub a 1 (n - 3)) with
     | Some _ -> "LT_LA_SFLD + " ^ fcn (String.sub a 1 (n - 3))
     | None   -> die path ("bad operand reference " ^ a))
  else if n > 1 && a.[0] = '%' then
    match fid_of fids (tail 1) with
    | Some _ -> "LT_LA_FLD + " ^ fcn (tail 1)
    | None   -> die path ("bad operand reference " ^ a)
  else die path ("bad operand reference " ^ a)

let mordsc path ods scs md =
  let i = match String.index_opt md '.' with
    | Some i -> i
    | None   -> die path (md ^ " is not an ordering and a scope") in
  let od = String.sub md 0 i in
  let sc = String.sub md (i + 1) (String.length md - i - 1) in
  if not (List.mem od ods) then die path ("unknown ordering " ^ od);
  if not (List.mem sc scs) then die path ("unknown scope " ^ sc);
  Printf.sprintf "LT_MNAMED | (uint16_t)LT_MPACK(%s, %s)" (iodname od) (iscname sc)

let step_of path ops mds rns tys srs shs ods scs o rest =
  let info =
    match List.find_opt (fun x -> x.iname = o) ops with
    | Some i -> i
    | None   -> die path (o ^ " is not an IR operation") in
  let (ts, tl) =
    List.partition (fun a -> String.length a > 0 && a.[0] = ':') rest in
  let sty = match ts with
    | []  -> "LT_IT_NONE"
    | [t] ->
      let tn = String.sub t 1 (String.length t - 1) in
      (match List.find_opt (fun (x, _, _) -> x = tn) tys with
       | Some x -> itcname x
       | None   -> die path ("unknown type " ^ tn))
    | _   -> die path (o ^ " names more than one type") in
  let (ms, args) =
    List.partition (fun a -> String.length a > 0 && a.[0] = '@') tl in
  let md = match ms with
    | []  -> ""
    | [m] -> String.sub m 1 (String.length m - 1)
    | _   -> die path (o ^ " names more than one mode") in
  let cm = List.mem "LT_IF_MODE" info.iflags in
  let rm = List.mem "LT_IF_RND" info.iflags in
  let sy = List.mem "LT_IF_SYSREG" info.iflags in
  let sp = List.mem "LT_IF_SHAPE" info.iflags in
  let mo = List.mem "LT_IF_MEMORD" info.iflags in
  if cm && md = "" then die path (o ^ " needs a mode");
  if sy && md = "" then die path (o ^ " needs a special register");
  if sp && md = "" then die path (o ^ " needs a matrix shape");
  if (not cm) && (not rm) && (not sy) && (not sp) && (not mo) && md <> "" then
    die path (o ^ " does not take a mode");
  if cm && not (List.mem md mds) then die path ("unknown mode " ^ md);
  if sy && not (List.mem md srs) then
    die path ("unknown special register " ^ md);
  if sp && not (List.mem md shs) then
    die path ("unknown matrix shape " ^ md);
  if rm && md <> "" && not (List.mem md rns) then
    die path ("unknown rounding mode " ^ md);
  let md = if rm && md = "" then "rne" else md in
  let mdn =
    if cm then imcname md
    else if sy then isrname md
    else if sp then mxcname md
    else if rm then irmname md
    else if mo && md <> "" then mordsc path ods scs md else "" in
  if List.length args <> info.iarity then
    die path (Printf.sprintf "%s takes %d operands, given %d"
                o info.iarity (List.length args));
  { sop = o; sargs = args; smode = mdn; sty = sty }

let lwname path = function
  | "="  -> "LT_LW_EQ" | "!=" -> "LT_LW_NE"
  | "<"  -> "LT_LW_LT" | "<=" -> "LT_LW_LE"
  | ">"  -> "LT_LW_GT" | ">=" -> "LT_LW_GE"
  | o    -> die path ("unknown comparison " ^ o)

let lwnum path w =
  match int_of_string_opt w with
  | Some v when v >= 0 && v <= 0xFFFFFFFF -> v
  | _ -> die path (w ^ " is not a field value")

let nocls = { cmd = ""; crg = ""; cwf = ""; cwo = ""; cwv = 0 }

let rec lclause path c = function
  | "mod" :: m :: r ->
    lclause path { c with cmd = if c.cmd = "" then m else c.cmd ^ "." ^ m } r
  | "in" :: g :: r  -> lclause path { c with crg = g } r
  | "when" :: f :: o :: v :: r ->
    if c.cwf <> "" then die path (f ^ " follows a when this rule already has");
    lclause path { c with cwf = f; cwo = lwname path o; cwv = lwnum path v } r
  | "when" :: _     -> die path "when needs a field, a comparison and a value"
  | r               -> (c, r)

let tspan path tgts rg =
  if rg = "" then ("0u", "255u")
  else begin
    let (l, h) = range path rg in
    let last = match List.rev tgts with
      | t :: _ -> t.tname
      | []     -> die path "no targets to range over" in
    let h = if h = "" then last else h in
    let e n = match idx_of tgts n with
      | Some _ -> "LT_G_" ^ String.uppercase_ascii n
      | None   -> die path ("unknown target " ^ n) in
    (e l, e h)
  end

let read_rule path ops mds rns tys srs shs ods scs tgts acc base ty c rest =
  let (lt, it) = match ltype_of ty with
    | Some t -> (t, "LT_IT_NONE")
    | None ->
      match List.find_opt (fun (t, _, _) -> t = ty) tys with
      | Some t -> ("LT_LT_ANY", itcname t)
      | None   -> die path ("unknown type " ^ ty) in
  let steps = ref [] and cur = ref [] in
  let flush () =
    (match List.rev !cur with
     | []          -> ()
     | o :: rest'  -> steps := step_of path ops mds rns tys srs shs ods scs o rest'
                                :: !steps);
    cur := [] in
  List.iter (fun tk ->
    if tk = ";" then flush ()
    else cur := (if String.length tk > 0 && tk.[String.length tk - 1] = ','
                 then String.sub tk 0 (String.length tk - 1) else tk) :: !cur) rest;
  flush ();
  if List.length !steps > 16 then
    die path (base ^ " needs more steps than a rule can hold");
  let (lo, hi) = tspan path tgts c.crg in
  acc := { lbase = base; lty = lt; lity = it; lmod = c.cmd;
           lsteps = List.rev !steps; lwhy = "0"; llo = lo; lhi = hi;
           lwf = c.cwf; lwo = c.cwo; lwv = c.cwv; lfmt = false } :: !acc

let read_refuse path codes tgts acc base c w =
  if not (List.exists (fun (_, nm, _) -> nm = w) codes) then
    die path ("unknown refusal code " ^ w);
  let f = String.length base > 1 && base.[0] = '@' in
  let n = if f then String.sub base 1 (String.length base - 1) else base in
  let (lo, hi) = tspan path tgts c.crg in
  acc := { lbase = n; lty = "LT_LT_ANY"; lity = "LT_IT_NONE"; lmod = c.cmd;
           lsteps = []; lwhy = wcname w; llo = lo; lhi = hi;
           lwf = c.cwf; lwo = c.cwo; lwv = c.cwv; lfmt = f } :: !acc

let read_lower path ops mds rns tys srs shs ods scs codes tgts =
  let pv = ref "" and acc = ref [] and ign = ref [] in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "format" :: _ -> ()
    | "ignore" :: rest -> ign := !ign @ rest
    | "lower" :: base :: ty :: tl ->
      (match lclause path nocls tl with
       | (c, "->" :: rest) ->
         read_rule path ops mds rns tys srs shs ods scs tgts acc base ty c rest
       | _ -> die path ("lower " ^ base ^ " has no arrow"))
    | "refuse" :: base :: tl ->
      (match lclause path nocls tl with
       | (c, w :: _) -> read_refuse path codes tgts acc base c w
       | _ -> die path ("refuse " ^ base ^ " names no code"))
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  if !pv = "" then die path "no source line";
  (!pv, List.rev !acc, !ign)

let read_cbank path srs =
  let pv = ref "" and acc = ref [] in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "format" :: _ -> ()
    | "cbank" :: o :: "->" :: r :: _ ->
      let v = try int_of_string o with _ -> die path ("offset " ^ o ^ " is not a number") in
      if v < 0 || v > 65535 then die path ("offset " ^ o ^ " is out of range");
      if r <> "zero" && not (List.mem r srs) then
        die path ("unknown special register " ^ r);
      acc := (v, r) :: !acc
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  if !pv = "" then die path "no source line";
  let l = List.rev !acc in
  List.iter (fun (v, _) ->
    List.iter (fun (w, _) -> ()) l;
    ignore v) l;
  List.iteri (fun i (v, _) ->
    List.iteri (fun j (w, _) ->
      if i <> j && v = w then
        die path (Printf.sprintf "offset %d is claimed twice" v)) l) l;
  (!pv, l)

let emit_cbank path prov pairs =
  let out = open_out_bin path in
  Printf.fprintf out "/* Generated from %s by gen/ltgen.ml. Do not edit. */
/* Changes here survive exactly one build. */

" path;
  output_string out "#include \"lt_sass.h\"

";
  output_string out "const lt_scb_t lt_sass_cbank[] = {
";
  List.iter (fun (v, r) ->
    Printf.fprintf out "    { %5uu, %s },
" v
      (if r = "zero" then "LT_SCB_ZERO" else isrname r)) pairs;
  output_string out "};

";
  output_string out "const uint32_t lt_sass_cbankn =
    (uint32_t)(sizeof lt_sass_cbank / sizeof lt_sass_cbank[0]);

";
  Printf.fprintf out "const char *const lt_sass_cbsrc = \"%s\";
" prov;
  close_out out

let read_notes path =
  let pv = ref "" and acc = ref [] and cur = ref None in
  let flush () = match !cur with
    | Some (n, t, f, i, a, b) -> acc := (n, t, f, i, a, Buffer.contents b) :: !acc
    | None -> () in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "format" :: _ -> ()
    | "note" :: n :: "type" :: t :: "flags" :: f :: "info" :: i :: "align" :: a :: _ ->
      flush ();
      cur := Some (n, int_of_string t, int_of_string f, int_of_string i,
                   int_of_string a, Buffer.create 512)
    | [h] ->
      (match !cur with
       | Some (_, _, _, _, _, b) -> Buffer.add_string b h
       | None -> die path "hex before any note")
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  flush ();
  if !pv = "" then die path "no source line";
  let l = List.rev !acc in
  List.iter (fun (n, _, _, _, _, h) ->
    if String.length h = 0 then die path (n ^ " has no bytes");
    if String.length h mod 2 <> 0 then die path (n ^ " has odd hex")) l;
  (!pv, l)

let emit_notes path prov notes =
  let out = open_out_bin path in
  Printf.fprintf out "/* Generated from %s by gen/ltgen.ml. Do not edit. */
/* Nothing you type in this file is remembered. */

" path;
  output_string out "#include \"lt_nv.h\"

";
  List.iteri (fun k (_, _, _, _, _, h) ->
    Printf.fprintf out "static const uint8_t B%d[] = {
" k;
    let n = String.length h / 2 in
    for i = 0 to n - 1 do
      if i mod 12 = 0 then output_string out "    ";
      Printf.fprintf out "0x%s," (String.sub h (i * 2) 2);
      if i mod 12 = 11 || i = n - 1 then output_string out "
"
      else output_string out " "
    done;
    output_string out "};

") notes;
  output_string out "const lt_nvn_t lt_nv_note[] = {
";
  List.iteri (fun k (n, t, f, i, a, h) ->
    Printf.fprintf out "    { %-20s %#xu, %#xu, %uu, %uu, B%d, %uu },
"
      ("\"" ^ n ^ "\",") t f i a k (String.length h / 2)) notes;
  output_string out "};

";
  output_string out "const uint32_t lt_nv_noten =
    (uint32_t)(sizeof lt_nv_note / sizeof lt_nv_note[0]);

";
  Printf.fprintf out "const char *const lt_nv_nsrc = \"%s\";
" prov;
  close_out out

let read_why path =
  let pv = ref "" and acc = ref [] in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "format" :: _ -> ()
    | "code" :: n :: nm :: rest ->
      let v = try int_of_string n with _ -> die path ("code " ^ n ^ " is not a number") in
      if v <= 0 || v > 65535 then die path ("code " ^ n ^ " is out of range");
      if rest = [] then die path ("code " ^ n ^ " has no text");
      acc := (v, nm, String.concat " " rest) :: !acc
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  if !pv = "" then die path "no source line";
  let l = List.rev !acc in
  List.iter (fun (v, nm, _) ->
    List.iter (fun (w, mm, _) ->
      if v = w && nm <> mm then
        die path (Printf.sprintf "code %d is claimed by %s and %s" v nm mm);
      if nm = mm && v <> w then
        die path (Printf.sprintf "%s is code %d and code %d" nm v w)) l) l;
  (!pv, l)

let emit_why hpath cpath prov codes =
  let h = open_out_bin hpath in
  output_string h "/* Generated from spec/why/codes.spec by gen/ltgen.ml. Do not edit. */
/* Blame gen/ltgen.ml, it is right there. */

";
  output_string h "#ifndef LT_WHY_IDS_H
#define LT_WHY_IDS_H

";
  List.iter (fun (v, nm, _) ->
    Printf.fprintf h "#define LT_W_%-9s %uu
" (String.uppercase_ascii nm) v) codes;
  output_string h "
#endif
";
  close_out h;
  let c = open_out_bin cpath in
  output_string c "/* Generated from spec/why/codes.spec by gen/ltgen.ml. Do not edit. */
/* Still generated. Still do not edit. */

";
  output_string c "#include \"lt_why.h\"

";
  output_string c "const lt_wmsg_t lt_why_msg[] = {
";
  List.iter (fun (v, nm, t) ->
    Printf.fprintf c "    { %3uu, %-11s %s },
" v ("\"" ^ nm ^ "\",")
      ("\"" ^ t ^ "\"")) codes;
  output_string c "};

";
  output_string c "const uint32_t lt_why_msgn =
    (uint32_t)(sizeof lt_why_msg / sizeof lt_why_msg[0]);

";
  Printf.fprintf c "const char *const lt_why_src = \"%s\";
" prov;
  close_out c

(* ---- Abend completion codes ---- *)

let hex3 path w =
  if String.length w <> 4 || w.[0] <> 'A' then
    die path (w ^ " is not an abend code in the A101 shape");
  match int_of_string_opt ("0x" ^ String.sub w 1 3) with
  | Some v when v >= 0x100 && v <= 0xFFF -> v
  | Some _ -> die path (w ^ " is below A100, which Booth owns")
  | None   -> die path (w ^ " is not an abend code in the A101 shape")

let read_abend path codes =
  let pv = ref "" and acc = ref [] in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "format" :: _ -> ()
    | "abend" :: c :: nm :: lo :: hi :: rest ->
      let v = hex3 path c in
      let l = try int_of_string lo with _ -> die path (lo ^ " is not a number") in
      let h = try int_of_string hi with _ -> die path (hi ^ " is not a number") in
      if l > h then die path (c ^ " runs backwards");
      if rest = [] then die path (c ^ " has no text");
      acc := (v, c, nm, l, h, String.concat " " rest) :: !acc
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  if !pv = "" then die path "no source line";
  let l = List.rev !acc in
  List.iter (fun (v, c, nm, lo, hi, _) ->
    List.iter (fun (w, d, mm, jo, jhi, _) ->
      if v = w && nm <> mm then die path (c ^ " is claimed by " ^ nm ^ " and " ^ mm);
      if nm = mm && v <> w then die path (nm ^ " is " ^ c ^ " and " ^ d);
      if v <> w && lo <> 0 && jo <> 0 && lo <= jhi && jo <= hi then
        die path (c ^ " and " ^ d ^ " both cover code " ^ string_of_int (max lo jo))) l) l;
  List.iter (fun (n, nm, _) ->
    let hits = List.filter (fun (_, _, _, lo, hi, _) -> lo <> 0 && n >= lo && n <= hi) l in
    match hits with
    | [_] -> ()
    | []  -> die path (Printf.sprintf "code %d %s falls in no abend band" n nm)
    | _   -> die path (Printf.sprintf "code %d %s falls in more than one band" n nm)) codes;
  (!pv, l)

let emit_abend hpath cpath prov bands =
  let h = open_out_bin hpath in
  output_string h "/* Generated from spec/why/abend.spec by gen/ltgen.ml. Do not edit. */
/* The completion code, not the reason. The reason is why_ids.h. */

";
  output_string h "#ifndef LT_ABD_IDS_H
#define LT_ABD_IDS_H

";
  List.iter (fun (v, _, nm, _, _, _) ->
    Printf.fprintf h "#define LT_AB_%-8s 0x%03Xu
" (String.uppercase_ascii nm) v) bands;
  output_string h "
#endif
";
  close_out h;
  let c = open_out_bin cpath in
  output_string c "/* Generated from spec/why/abend.spec by gen/ltgen.ml. Do not edit. */
/* Hand-editing a completion code is how a manual stops matching a dump. */

";
  output_string c "#include \"lt_abd.h\"

";
  output_string c "const lt_amsg_t lt_abd_msg[] = {
";
  List.iter (fun (v, c4, nm, lo, hi, t) ->
    Printf.fprintf c "    { 0x%03Xu, %-7s %-11s %3uu, %3uu, %s },
" v
      ("\"" ^ c4 ^ "\",") ("\"" ^ nm ^ "\",") lo hi ("\"" ^ t ^ "\"")) bands;
  output_string c "};

";
  output_string c "const uint32_t lt_abd_msgn =
    (uint32_t)(sizeof lt_abd_msg / sizeof lt_abd_msg[0]);

";
  Printf.fprintf c "const char *const lt_abd_src = \"%s\";
" prov;
  close_out c

(* ---- The KFD ioctl surface ---- *)

type kioc = { kinm : string; kinr : int; kidr : string; kidb : int;
              kisz : int; kirq : int }
type kfld = { kfio : string; kfnm : string; kfof : int; kfwd : int }

let kdirb path d =
  match d with
  | "none" -> 0
  | "w"    -> 1
  | "r"    -> 2
  | "rw"   -> 3
  | _      -> die path (d ^ " is not a direction")

let knum path w =
  match int_of_string_opt w with
  | Some v -> v
  | None   -> die path (w ^ " is not a number")

let unpre s p =
  let n = String.length p in
  if String.length s >= n && String.sub s 0 n = p
  then Some (String.sub s n (String.length s - n)) else None

let kcname path n =
  match unpre n "kfd_ioc_" with
  | Some s -> s
  | None ->
    (match unpre n "kfd_" with
     | Some s -> s
     | None -> die path (n ^ " does not begin kfd_"))

let kckreq path x =
  let want = (x.kidb lsl 30) lor (x.kisz lsl 16)
             lor (0x4B lsl 8) lor x.kinr in
  if want <> x.kirq then
    die path (Printf.sprintf
                "%s carries request 0x%08X, but %s of %d bytes at nr 0x%02X encodes to 0x%08X"
                x.kinm x.kirq x.kidr x.kisz x.kinr want)

let kckfld path ic f =
  match List.find_opt (fun x -> x.kinm = f.kfio) ic with
  | None -> die path (f.kfnm ^ " belongs to no ioctl named " ^ f.kfio)
  | Some x ->
    if f.kfof < 0 || f.kfof > x.kisz then
      die path (f.kfio ^ "." ^ f.kfnm ^ " begins outside the argument");
    if f.kfwd < 0 || f.kfof + f.kfwd > x.kisz then
      die path (f.kfio ^ "." ^ f.kfnm ^ " runs past the end of the argument");
    if f.kfwd > 0xFFFF then die path (f.kfnm ^ " is wider than a field width holds");
    if f.kfof > 0xFFFF then die path (f.kfnm ^ " sits further in than an offset holds");
    if (f.kfwd = 2 || f.kfwd = 4 || f.kfwd = 8) && f.kfof mod f.kfwd <> 0 then
      die path (f.kfio ^ "." ^ f.kfnm ^ " is not naturally aligned")

let read_kfd path =
  let pv = ref "" and mj = ref (-1) and mn = ref (-1) in
  let ic = ref [] and fd = ref [] and cs = ref [] in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "format" :: _ -> ()
    | "version" :: a :: b :: _ -> mj := knum path a; mn := knum path b
    | "ioctl" :: nm :: nr :: dr :: sz :: rq :: _ ->
      ic := { kinm = nm; kinr = knum path nr; kidr = dr; kidb = kdirb path dr;
              kisz = knum path sz; kirq = knum path rq } :: !ic
    | "field" :: io :: fn :: o :: wd :: _ ->
      fd := { kfio = io; kfnm = fn; kfof = knum path o; kfwd = knum path wd } :: !fd
    | "const" :: cn :: v :: _ -> cs := (kcname path cn, knum path v) :: !cs
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  if !pv = "" then die path "no source line; every format states where it came from";
  if !mj < 0 then die path "no version line";
  let ic = List.rev !ic and fd = List.rev !fd and cs = List.rev !cs in
  if ic = [] then die path "no ioctl line";
  List.iter (fun x ->
    if x.kinr < 1 || x.kinr > 255 then die path (x.kinm ^ " has no plausible nr");
    if x.kisz < 0 || x.kisz > 4096 then die path (x.kinm ^ " has no plausible size");
    kckreq path x;
    List.iter (fun y ->
      if x != y && x.kinm = y.kinm then die path (x.kinm ^ " is declared twice");
      if x != y && x.kinr = y.kinr then
        die path (Printf.sprintf "nr 0x%02X is claimed by %s and %s"
                    x.kinr x.kinm y.kinm)) ic) ic;
  List.iter (fun f -> kckfld path ic f) fd;
  List.iter (fun a -> List.iter (fun b ->
    if a != b && a.kfio = b.kfio then begin
      if a.kfnm = b.kfnm then die path (a.kfio ^ " names " ^ a.kfnm ^ " twice");
      if a.kfwd > 0 && b.kfwd > 0
         && a.kfof < b.kfof + b.kfwd && b.kfof < a.kfof + a.kfwd then
        die path (a.kfio ^ ": " ^ a.kfnm ^ " and " ^ b.kfnm ^ " overlap")
    end) fd) fd;
  List.iter (fun (n, v) -> List.iter (fun (m, w) ->
    if n = m && v <> w then die path (n ^ " is two different constants")) cs) cs;
  (!pv, !mj, !mn, ic, fd, cs)

let emit_kfd hpath cpath prov mj mn ic fd cs =
  let up = String.uppercase_ascii in
  let h = open_out_bin hpath in
  output_string h "/* Generated from spec/kfd/ioctl.spec by gen/ltgen.ml. Do not edit. */\n";
  output_string h "/* The kernel's own numbers. One typed in by hand is a device that stops passing. */\n\n";
  output_string h "#ifndef LT_KFD_IDS_H\n#define LT_KFD_IDS_H\n\n#include <stdint.h>\n\n";
  Printf.fprintf h "#define LT_KFD_MAJOR %2uu\n" mj;
  Printf.fprintf h "#define LT_KFD_MINOR %2uu\n" mn;
  output_string h "#define LT_KFD_BASE  0x4Bu\n";
  Printf.fprintf h "#define LT_KFD_NIOC  %2uu\n\n" (List.length ic);
  output_string h "typedef enum {\n";
  List.iteri (fun i x ->
    Printf.fprintf h "    LT_KI_%-34s = %2d,\n" (up x.kinm) i) ic;
  Printf.fprintf h "    LT_KI_%-34s = %2d\n} lt_kioc_t;\n\n" "NONE" (List.length ic);
  List.iter (fun x ->
    Printf.fprintf h "#define LT_KR_%-34s 0x%08Xu\n" (up x.kinm) x.kirq) ic;
  output_string h "\n";
  List.iter (fun x ->
    Printf.fprintf h "#define LT_KS_%-34s %5uu\n" (up x.kinm) x.kisz) ic;
  output_string h "\n";
  List.iter (fun f ->
    Printf.fprintf h "#define LT_KF_%-34s 0x%04X%04Xu\n"
      (up (f.kfio ^ "_" ^ f.kfnm)) f.kfwd f.kfof) fd;
  output_string h "\n";
  List.iter (fun (n, v) ->
    Printf.fprintf h "#define LT_KC_%-34s 0x%08Xu\n" (up n) v) cs;
  output_string h "\ntypedef struct {\n    uint32_t    req;\n    uint32_t    size;\n";
  output_string h "    uint8_t     nr;\n    uint8_t     dir;\n    const char *name;\n} lt_kent_t;\n\n";
  output_string h "typedef struct {\n    lt_kioc_t   ioc;\n    uint16_t    off;\n";
  output_string h "    uint16_t    wid;\n    const char *name;\n} lt_kfl_t;\n\n";
  output_string h "extern const lt_kent_t   lt_kfd_ioc[];\nextern const uint32_t    lt_kfd_nioc;\n";
  output_string h "extern const lt_kfl_t    lt_kfd_fld[];\nextern const uint32_t    lt_kfd_fldn;\n";
  output_string h "extern const char *const lt_kfd_src;\n";
  output_string h "\n#endif\n";
  close_out h;
  let c = open_out_bin cpath in
  output_string c "/* Generated from spec/kfd/ioctl.spec by gen/ltgen.ml. Do not edit. */\n";
  output_string c "/* What the surface is, so a refusal can name what it refused. */\n\n";
  output_string c "#include \"kfd_ids.h\"\n\n";
  output_string c "const lt_kent_t lt_kfd_ioc[] = {\n";
  List.iter (fun x ->
    Printf.fprintf c "    { 0x%08Xu, %5uu, 0x%02Xu, %uu, %s },\n"
      x.kirq x.kisz x.kinr x.kidb ("\"" ^ x.kinm ^ "\"")) ic;
  output_string c "};\n\n";
  output_string c "const uint32_t lt_kfd_nioc =\n    (uint32_t)(sizeof lt_kfd_ioc / sizeof lt_kfd_ioc[0]);\n\n";
  output_string c "const lt_kfl_t lt_kfd_fld[] = {\n";
  List.iter (fun f ->
    Printf.fprintf c "    { LT_KI_%-34s %5uu, %3uu, %s },\n"
      (up f.kfio ^ ",") f.kfof f.kfwd ("\"" ^ f.kfnm ^ "\"")) fd;
  output_string c "};\n\n";
  output_string c "const uint32_t lt_kfd_fldn =\n    (uint32_t)(sizeof lt_kfd_fld / sizeof lt_kfd_fld[0]);\n\n";
  Printf.fprintf c "const char *const lt_kfd_src = \"%s\";\n" prov;
  close_out c

(* ---- Packet layouts ---- *)

type apk = { apnm : string; apsz : int }
type afl = { afpk : string; afnm : string; afof : int; afwd : int }
type abt = { abnm : string; ablo : int; abwd : int }

let read_aql path =
  let pv = ref "" and pk = ref [] and fl = ref [] and bt = ref [] and cs = ref [] in
  let fmt = ref "" in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "format" :: f :: _ -> fmt := f
    | "isa" :: _ | "format" :: _ -> ()
    | "packet" :: nm :: sz :: _ -> pk := { apnm = nm; apsz = knum path sz } :: !pk
    | "field" :: p :: nm :: o :: wd :: _ ->
      fl := { afpk = p; afnm = nm; afof = knum path o; afwd = knum path wd } :: !fl
    | "bits" :: nm :: lo :: wd :: _ ->
      bt := { abnm = nm; ablo = knum path lo; abwd = knum path wd } :: !bt
    | "const" :: nm :: v :: _ -> cs := (nm, knum path v) :: !cs
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  if !pv = "" then die path "no source line; every format states where it came from";
  let pk = List.rev !pk and fl = List.rev !fl in
  let bt = List.rev !bt and cs = List.rev !cs in
  List.iter (fun p ->
    if p.apsz <= 0 || p.apsz > 4096 then die path (p.apnm ^ " has no plausible size");
    let cov = ref 0 in
    List.iter (fun f -> if f.afpk = p.apnm then cov := !cov + f.afwd) fl;
    if !fmt <> "pkt" && !cov <> p.apsz then
      die path (Printf.sprintf "%s is %d bytes and its fields cover %d"
                  p.apnm p.apsz !cov)) pk;
  List.iter (fun f ->
    match List.find_opt (fun p -> p.apnm = f.afpk) pk with
    | None -> die path (f.afnm ^ " belongs to no packet named " ^ f.afpk)
    | Some p ->
      if !fmt <> "pkt" && f.afwd <> 1 && f.afwd <> 2 && f.afwd <> 4 && f.afwd <> 8 then
        die path (f.afpk ^ "." ^ f.afnm ^ " is not one, two, four or eight bytes");
      if f.afof < 0 || f.afof + f.afwd > p.apsz then
        die path (f.afpk ^ "." ^ f.afnm ^ " runs past the end of the packet");
      if !fmt <> "pkt" && f.afof mod f.afwd <> 0 then
        die path (f.afpk ^ "." ^ f.afnm ^ " is not naturally aligned")) fl;
  List.iter (fun a -> List.iter (fun b ->
    if a != b && a.afpk = b.afpk then begin
      if a.afnm = b.afnm then die path (a.afpk ^ " names " ^ a.afnm ^ " twice");
      if !fmt <> "pkt" && a.afof < b.afof + b.afwd && b.afof < a.afof + a.afwd then
        die path (a.afpk ^ ": " ^ a.afnm ^ " and " ^ b.afnm ^ " overlap")
    end) fl) fl;
  List.iter (fun b ->
    if b.abwd < 1 || b.ablo < 0 || b.ablo + b.abwd > 64 then
      die path (b.abnm ^ " does not fit a sixty-four bit word")) bt;
  (!pv, pk, fl, bt, cs)

let emit_aql hpath cpath guard pfx prov pk fl bt cs =
  let up = String.uppercase_ascii in
  let h = open_out_bin hpath in
  Printf.fprintf h "/* Generated from spec/kfd by gen/ltgen.ml. Do not edit. */\n";
  Printf.fprintf h "/* Offsets, so a packet is read as bytes and never as a struct. */\n\n";
  Printf.fprintf h "#ifndef %s\n#define %s\n\n#include <stdint.h>\n\n" guard guard;
  List.iter (fun p ->
    Printf.fprintf h "#define %sZ_%-22s %4uu\n" pfx (up p.apnm) p.apsz) pk;
  output_string h "\n";
  List.iter (fun f ->
    Printf.fprintf h "#define %s%-24s 0x%04X%04Xu\n" pfx
      (up (f.afpk ^ "_" ^ f.afnm)) f.afwd f.afof) fl;
  output_string h "\n";
  List.iter (fun b ->
    Printf.fprintf h "#define %sB_%-22s 0x%04X%04Xu\n" pfx (up b.abnm) b.abwd b.ablo) bt;
  output_string h "\n";
  List.iter (fun (n, v) ->
    Printf.fprintf h "#define %s%-24s %5uu\n" pfx (up n) v) cs;
  Printf.fprintf h "\nextern const char *const %ssrc;\n" (String.lowercase_ascii pfx);
  Printf.fprintf h "\ntypedef struct {\n    const char *name;\n    uint64_t    val;\n} %scst_t;\n"
    (String.lowercase_ascii pfx);
  Printf.fprintf h "\nextern const %scst_t %scst[];\nextern const uint32_t %scstn;\n"
    (String.lowercase_ascii pfx) (String.lowercase_ascii pfx) (String.lowercase_ascii pfx);
  output_string h "\n#endif\n";
  close_out h;
  let c = open_out_bin cpath in
  Printf.fprintf c "/* Generated from spec/kfd by gen/ltgen.ml. Do not edit. */\n";
  Printf.fprintf c "/* Where the layout came from, carried into the binary. */\n\n";
  Printf.fprintf c "#include \"%s\"\n\n" (Filename.basename hpath);
  Printf.fprintf c "const char *const %ssrc = \"%s\";\n\n"
    (String.lowercase_ascii pfx) prov;
  Printf.fprintf c "const %scst_t %scst[] = {\n" (String.lowercase_ascii pfx)
    (String.lowercase_ascii pfx);
  List.iter (fun (n, v) ->
    Printf.fprintf c "    { %s %uull },\n" ("\"" ^ n ^ "\",") v) cs;
  if cs = [] then output_string c "    { \"\", 0u },\n";
  output_string c "};\n\n";
  Printf.fprintf c "const uint32_t %scstn = %uu;\n" (String.lowercase_ascii pfx)
    (List.length cs);
  close_out c

(* ---- The network on chip ---- *)

type nkd = { nksh : char; nknm : string }
type npt = { npnm : string; npw : int; nph : int; npab : int; npsr : string;
             mutable nprw : string list }
type ntl = { ntpt : string; ntkd : string; ntsz : int; ntsr : string }
type nnu = { nupt : string; nukd : string; nuhi : int; nusr : string }
type ncs = { ncnm : string; ncv : int; ncsr : string }
type nbt = { nbnm : string; nblo : int; nbwd : int; nbsr : string }

let read_noc path =
  let pv = ref "" and cur = ref "" in
  let kd = ref [] and pt = ref [] and tl = ref [] in
  let nu = ref [] and cs = ref [] and bt = ref [] in
  let last () =
    match !pt with
    | p :: _ -> p
    | []     -> die path "a row was given before any part" in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> cur := s; if !pv = "" then pv := s
    | "isa" :: _ | "format" :: _ -> ()
    | "kind" :: sh :: nm :: _ ->
      if String.length sh <> 1 then die path (sh ^ " is not one character");
      kd := { nksh = sh.[0]; nknm = nm } :: !kd
    | "part" :: nm :: w2 :: h :: ab :: _ ->
      pt := { npnm = nm; npw = knum path w2; nph = knum path h;
              npab = knum path ab; npsr = !cur; nprw = [] } :: !pt
    | "row" :: nm :: r :: _ ->
      let p = last () in
      if p.npnm <> nm then die path (nm ^ " has a row after part " ^ p.npnm);
      p.nprw <- r :: p.nprw
    | "tile" :: p :: k :: sz :: _ ->
      tl := { ntpt = p; ntkd = k; ntsz = knum path sz; ntsr = !cur } :: !tl
    | "niu" :: p :: k :: hi :: _ ->
      nu := { nupt = p; nukd = k; nuhi = knum path hi; nusr = !cur } :: !nu
    | "const" :: nm :: v :: _ ->
      cs := { ncnm = nm; ncv = knum path v; ncsr = !cur } :: !cs
    | "bits" :: nm :: lo :: wd :: _ ->
      bt := { nbnm = nm; nblo = knum path lo; nbwd = knum path wd;
              nbsr = !cur } :: !bt
    | w2 :: _ -> die path ("unexpected directive " ^ w2)
    | [] -> ()) (lines path);
  if !pv = "" then die path "no source line; every format states where it came from";
  let kd = List.rev !kd and pt = List.rev !pt in
  let tl = List.rev !tl and nu = List.rev !nu in
  let cs = List.rev !cs and bt = List.rev !bt in
  if kd = [] then die path "no tile kinds, so a grid says nothing";
  if (List.hd kd).nknm <> "empty" then die path "the first kind must be empty";
  if pt = [] then die path "no part, so there is no grid to generate";
  List.iter (fun a -> List.iter (fun b ->
    if a != b && (a.nksh = b.nksh || a.nknm = b.nknm) then
      die path (a.nknm ^ " and " ^ b.nknm ^ " are the same kind")) kd) kd;
  List.iter (fun a -> List.iter (fun b ->
    if a != b && a.npnm = b.npnm then
      die path (a.npnm ^ " is named twice")) pt) pt;
  let kind n = List.exists (fun k -> k.nknm = n) kd in
  let part n = List.exists (fun p -> p.npnm = n) pt in
  List.iter (fun p ->
    if p.npw < 1 || p.npw > 64 || p.nph < 1 || p.nph > 64 then
      die path (p.npnm ^ " has no plausible grid");
    if p.npab < 1 || p.npab > 64 then
      die path (p.npnm ^ " has no plausible address width");
    let rw = List.rev p.nprw in
    if List.length rw <> p.nph then
      die path (Printf.sprintf "%s is %d rows tall and %d were given"
                  p.npnm p.nph (List.length rw));
    List.iter (fun r ->
      if String.length r <> p.npw then
        die path (Printf.sprintf "%s is %d wide and a row is %d"
                    p.npnm p.npw (String.length r));
      String.iter (fun ch ->
        if not (List.exists (fun k -> k.nksh = ch) kd) then
          die path (String.make 1 ch ^ " names no tile kind")) r) rw) pt;
  List.iter (fun t ->
    if not (part t.ntpt) then die path (t.ntpt ^ " is no part this file names");
    if not (kind t.ntkd) then die path (t.ntkd ^ " is no tile kind");
    if t.ntsz <= 0 then die path (t.ntpt ^ " gives " ^ t.ntkd ^ " no size")) tl;
  List.iter (fun u ->
    if not (part u.nupt) then die path (u.nupt ^ " is no part this file names");
    if not (kind u.nukd) then die path (u.nukd ^ " is no tile kind")) nu;
  List.iter (fun a -> List.iter (fun b ->
    if a != b && a.ntpt = b.ntpt && a.ntkd = b.ntkd then
      die path (a.ntpt ^ " gives " ^ a.ntkd ^ " two sizes")) tl) tl;
  List.iter (fun a -> List.iter (fun b ->
    if a != b && a.nupt = b.nupt && a.nukd = b.nukd then
      die path (a.nupt ^ " gives " ^ a.nukd ^ " two NIU bases")) nu) nu;
  List.iter (fun b ->
    if b.nbwd < 1 || b.nblo < 0 || b.nblo + b.nbwd > 64 then
      die path (b.nbnm ^ " does not fit a sixty-four bit word")) bt;
  List.iter (fun a -> List.iter (fun b ->
    if a != b && a.ncnm = b.ncnm then
      die path (a.ncnm ^ " is two different constants")) cs) cs;
  List.iter (fun a -> List.iter (fun b ->
    if a != b && a.nbnm = b.nbnm then
      die path (a.nbnm ^ " is two different bit fields")) bt) bt;
  (!pv, kd, pt, tl, nu, cs, bt)

let emit_noc hpath cpath prov kd pt tl nu cs bt =
  let up = String.uppercase_ascii in
  let nk = List.length kd and np = List.length pt in
  let h = open_out_bin hpath in
  output_string h "/* Generated from spec/tt/noc.spec by gen/ltgen.ml. Do not edit. */\n";
  output_string h "/* The grid came out of the diagram the documentation draws itself with. */\n\n";
  output_string h "#ifndef LT_NOC_IDS_H\n#define LT_NOC_IDS_H\n\n#include <stdint.h>\n\n";
  Printf.fprintf h "#define LT_NOC_NKIND %4uu\n" nk;
  Printf.fprintf h "#define LT_NOC_NPART %4uu\n" np;
  Printf.fprintf h "#define LT_NOC_MAXW  %4uu\n"
    (List.fold_left (fun a p -> max a p.npw) 1 pt);
  Printf.fprintf h "#define LT_NOC_MAXH  %4uu\n"
    (List.fold_left (fun a p -> max a p.nph) 1 pt);
  Printf.fprintf h "#define LT_NOC_MAXT  %4uu\n\n"
    (List.fold_left (fun a p -> max a (p.npw * p.nph)) 1 pt);
  output_string h "typedef enum {\n";
  List.iteri (fun i k ->
    Printf.fprintf h "    LT_NK_%-10s = %2d,\n" (up k.nknm) i) kd;
  Printf.fprintf h "    LT_NK_%-10s = %2d\n} lt_nkin_t;\n\n" "COUNT" nk;
  output_string h "typedef enum {\n";
  List.iteri (fun i p ->
    Printf.fprintf h "    LT_NP_%-10s = %2d,\n" (up p.npnm) i) pt;
  Printf.fprintf h "    LT_NP_%-10s = %2d\n} lt_npart_t;\n\n" "COUNT" np;
  List.iter (fun x ->
    Printf.fprintf h "#define LT_NC_%-20s %14uull\n" (up x.ncnm) x.ncv) cs;
  output_string h "\n";
  List.iter (fun b ->
    Printf.fprintf h "#define LT_NB_%-20s 0x%04X%04Xu\n"
      (up b.nbnm) b.nbwd b.nblo) bt;
  output_string h "\ntypedef struct {\n    const char *name;\n    const char *src;\n";
  output_string h "    uint8_t     w;\n    uint8_t     h;\n    uint8_t     abits;\n";
  output_string h "    uint16_t    at;\n} lt_ngeo_t;\n\n";
  output_string h "typedef struct {\n    const char *name;\n    uint64_t    val;\n";
  output_string h "    const char *src;\n} lt_ncst_t;\n\n";
  output_string h "extern const lt_ngeo_t   lt_noc_geo[];\n";
  output_string h "extern const uint8_t     lt_noc_grid[];\n";
  output_string h "extern const uint32_t    lt_noc_gridn;\n";
  output_string h "extern const uint64_t    lt_noc_size[LT_NOC_NPART][LT_NK_COUNT];\n";
  output_string h "extern const uint64_t    lt_noc_niu[LT_NOC_NPART][LT_NK_COUNT];\n";
  output_string h "extern const uint8_t     lt_noc_hniu[LT_NOC_NPART][LT_NK_COUNT];\n";
  output_string h "extern const char *const lt_noc_kind[];\n";
  output_string h "extern const lt_ncst_t   lt_noc_cst[];\n";
  output_string h "extern const uint32_t    lt_noc_cstn;\n";
  output_string h "extern const char *const lt_noc_src;\n";
  output_string h "\n#endif\n";
  close_out h;
  let c = open_out_bin cpath in
  output_string c "/* Generated from spec/tt/noc.spec by gen/ltgen.ml. Do not edit. */\n";
  output_string c "/* Where each fact was read, carried into the binary beside the fact. */\n\n";
  Printf.fprintf c "#include \"%s\"\n\n" (Filename.basename hpath);
  Printf.fprintf c "const char *const lt_noc_src = \"%s\";\n\n" prov;
  output_string c "const char *const lt_noc_kind[] = {\n";
  List.iter (fun k -> Printf.fprintf c "    \"%s\",\n" k.nknm) kd;
  output_string c "};\n\n";
  let at = ref 0 in
  output_string c "const lt_ngeo_t lt_noc_geo[] = {\n";
  List.iter (fun p ->
    Printf.fprintf c "    { \"%s\", \"%s\", %2uu, %2uu, %2uu, %4uu },\n"
      p.npnm p.npsr p.npw p.nph p.npab !at;
    at := !at + p.npw * p.nph) pt;
  output_string c "};\n\n";
  output_string c "const uint8_t lt_noc_grid[] = {\n";
  List.iter (fun p ->
    List.iter (fun r ->
      output_string c "    ";
      String.iter (fun ch ->
        let i = ref 0 in
        List.iteri (fun j k -> if k.nksh = ch then i := j) kd;
        Printf.fprintf c "%uu, " !i) r;
      Printf.fprintf c "/* %s */\n" p.npnm) (List.rev p.nprw)) pt;
  output_string c "};\n\n";
  Printf.fprintf c "const uint32_t lt_noc_gridn = %uu;\n\n" !at;
  let cell nm f =
    Printf.fprintf c "%s = {\n" nm;
    List.iter (fun p ->
      output_string c "    {";
      List.iter (fun k -> Printf.fprintf c " %s," (f p k)) kd;
      output_string c " },\n") pt;
    output_string c "};\n\n" in
  cell "const uint64_t lt_noc_size[LT_NOC_NPART][LT_NK_COUNT]"
    (fun p k ->
       match List.find_opt (fun t -> t.ntpt = p.npnm && t.ntkd = k.nknm) tl with
       | Some t -> Printf.sprintf "%uull" t.ntsz
       | None   -> "0ull");
  cell "const uint64_t lt_noc_niu[LT_NOC_NPART][LT_NK_COUNT]"
    (fun p k ->
       match List.find_opt (fun u -> u.nupt = p.npnm && u.nukd = k.nknm) nu with
       | Some u -> Printf.sprintf "0x%X00000000ull" u.nuhi
       | None   -> "0ull");
  cell "const uint8_t lt_noc_hniu[LT_NOC_NPART][LT_NK_COUNT]"
    (fun p k ->
       if List.exists (fun u -> u.nupt = p.npnm && u.nukd = k.nknm) nu
       then "1u" else "0u");
  output_string c "const lt_ncst_t lt_noc_cst[] = {\n";
  List.iter (fun x ->
    Printf.fprintf c "    { \"%s\", %uull, \"%s\" },\n" x.ncnm x.ncv x.ncsr) cs;
  List.iter (fun b ->
    Printf.fprintf c "    { \"%s\", 0x%04X%04Xull, \"%s\" },\n"
      b.nbnm b.nbwd b.nblo b.nbsr) bt;
  output_string c "};\n\n";
  Printf.fprintf c "const uint32_t lt_noc_cstn = %uu;\n"
    (List.length cs + List.length bt);
  close_out c

(* ---- Register blocks ---- *)

type rreg = { rrnm : string; rrseg : int; rroff : int; rrkind : string; rrrst : int }
type rbit = { rbreg : string; rbnm : string; rblo : int; rbwd : int }
type rblk = { rbnam : string; rbmaj : int; rbmin : int; rbrev : int;
              rbprov : string; rbregs : rreg list; rbbits : rbit list }

let rkind path k =
  match k with
  | "s" -> 0
  | "p" -> 1
  | "w" -> 2
  | _   -> die path (k ^ " is not a register kind")

let read_reg path =
  let pv = ref "" and nm = ref "" and ver = ref (0, 0, 0) in
  let rs = ref [] and bs = ref [] in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "format" :: _ | "reset" :: _ -> ()
    | "block" :: n :: a :: b :: c :: _ ->
      nm := n; ver := (knum path a, knum path b, knum path c)
    | "reg" :: n :: sg :: o :: k :: v :: _ ->
      rs := { rrnm = n; rrseg = knum path sg; rroff = knum path o;
              rrkind = k; rrrst = knum path v } :: !rs
    | "bits" :: r :: f :: lo :: wd :: _ ->
      bs := { rbreg = r; rbnm = f; rblo = knum path lo; rbwd = knum path wd } :: !bs
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  if !pv = "" then die path "no source line; every format states where it came from";
  if !nm = "" then die path "no block line";
  let rs = List.rev !rs and bs = List.rev !bs in
  if rs = [] then die path "no reg line";
  List.iter (fun r ->
    if r.rrseg < 0 || r.rrseg > 5 then die path (r.rrnm ^ " has no plausible segment");
    if r.rroff < 0 || r.rroff > 0x0FFFFFFF then die path (r.rrnm ^ " has no plausible offset");
    ignore (rkind path r.rrkind);
    List.iter (fun q ->
      if r != q && r.rrnm = q.rrnm then die path (r.rrnm ^ " is declared twice");
      if r != q && r.rrseg = q.rrseg && r.rroff = q.rroff then
        die path (Printf.sprintf "%s and %s share segment %d offset 0x%x"
                    r.rrnm q.rrnm r.rrseg r.rroff)) rs) rs;
  List.iter (fun b ->
    if not (List.exists (fun r -> r.rrnm = b.rbreg) rs) then
      die path (b.rbnm ^ " belongs to no register named " ^ b.rbreg);
    if b.rbwd < 1 || b.rblo < 0 || b.rblo + b.rbwd > 32 then
      die path (b.rbreg ^ "." ^ b.rbnm ^ " does not fit a register")) bs;
  let (a, b, c) = !ver in
  { rbnam = !nm; rbmaj = a; rbmin = b; rbrev = c; rbprov = !pv; rbregs = rs; rbbits = bs }

let rcode r = (r.rrseg lsl 28) lor r.rroff

let emit_reg hpath cpath blk =
  let up = String.uppercase_ascii in
  let pfx = up blk.rbnam in
  let h = open_out_bin hpath in
  Printf.fprintf h "/* Generated from spec/reg/%s.spec by gen/ltgen.ml. Do not edit. */\n"
    (Filename.chop_suffix (Filename.basename hpath) ".h" |> fun s -> String.sub s 4 (String.length s - 4));
  output_string h "/* Where the kernel puts the register, so the model never has to guess. */\n\n";
  Printf.fprintf h "#ifndef LT_REG_%s_H\n#define LT_REG_%s_H\n\n#include \"reg_ids.h\"\n\n" pfx pfx;
  Printf.fprintf h "#define LT_RG_%s_MAJ %uu\n#define LT_RG_%s_MIN %uu\n#define LT_RG_%s_REV %uu\n\n"
    pfx blk.rbmaj pfx blk.rbmin pfx blk.rbrev;
  List.iter (fun r ->
    Printf.fprintf h "#define LT_R_%s_%-48s 0x%08Xu\n" pfx (up r.rrnm) (rcode r)) blk.rbregs;
  output_string h "\n";
  List.iter (fun b ->
    Printf.fprintf h "#define LT_RB_%s_%-48s 0x%04X%04Xu\n" pfx
      (up (b.rbreg ^ "_" ^ b.rbnm)) b.rbwd b.rblo) blk.rbbits;
  Printf.fprintf h "\nextern const lt_rgent_t   lt_rg_%s[];\nextern const uint32_t     lt_rg_%sn;\n"
    blk.rbnam blk.rbnam;
  Printf.fprintf h "extern const char *const  lt_rg_%ssrc;\n\n#endif\n" blk.rbnam;
  close_out h;
  let sorted = List.sort (fun a b -> compare (rcode a) (rcode b)) blk.rbregs in
  let c = open_out_bin cpath in
  Printf.fprintf c "/* Generated from spec/reg by gen/ltgen.ml. Do not edit. */\n";
  output_string c "/* One row per register, in address order, so a refusal can say its name. */\n\n";
  Printf.fprintf c "#include \"%s\"\n\n" (Filename.basename hpath);
  Printf.fprintf c "const lt_rgent_t lt_rg_%s[] = {\n" blk.rbnam;
  List.iter (fun r ->
    Printf.fprintf c "    { 0x%08Xu, 0x%08Xu, %uu, %s },\n" (rcode r) r.rrrst
      (rkind "" r.rrkind) ("\"" ^ r.rrnm ^ "\"")) sorted;
  output_string c "};\n\n";
  Printf.fprintf c "const uint32_t lt_rg_%sn =\n    (uint32_t)(sizeof lt_rg_%s / sizeof lt_rg_%s[0]);\n\n"
    blk.rbnam blk.rbnam blk.rbnam;
  Printf.fprintf c "const char *const lt_rg_%ssrc = \"%s\";\n" blk.rbnam blk.rbprov;
  close_out c

(* ---- One ASIC as a list of block versions ---- *)

type ablk = { abblk : string; abhw : int; abmaj : int; abmin : int; abrev : int;
              abfile : string; abbase : int list }
type asic = { asnm : string; asprov : string; asblk : ablk list }

let read_asic path hwids =
  let pv = ref "" and nm = ref "" and bl = ref [] in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "format" :: _ -> ()
    | "asic" :: n :: _ -> nm := n
    | "block" :: b :: hw :: a :: mi :: r :: f :: bases ->
      let id = match List.assoc_opt hw hwids with
        | Some v -> v
        | None -> die path (hw ^ " is no hardware id spec/reg/disc.spec knows") in
      bl := { abblk = b; abhw = id; abmaj = knum path a; abmin = knum path mi;
              abrev = knum path r; abfile = f; abbase = List.map (knum path) bases } :: !bl
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  if !pv = "" then die path "no source line; every format states where it came from";
  if !nm = "" then die path "no asic line";
  let bl = List.rev !bl in
  if bl = [] then die path "no block line";
  List.iter (fun b ->
    if List.length b.abbase <> 6 then die path (b.abblk ^ " does not carry six bases");
    List.iter (fun q -> if b != q && b.abblk = q.abblk then
                  die path (b.abblk ^ " is listed twice")) bl) bl;
  { asnm = !nm; asprov = !pv; asblk = bl }

let emit_regids hpath cpath asics =
  let up = String.uppercase_ascii in
  let blks = List.fold_left (fun acc a ->
    List.fold_left (fun acc b -> if List.mem b.abblk acc then acc else acc @ [b.abblk])
      acc a.asblk) [] asics in
  let h = open_out_bin hpath in
  output_string h "/* Generated from spec/reg by gen/ltgen.ml. Do not edit. */\n";
  output_string h "/* A block is a version of a register file; an ASIC is a list of them. */\n\n";
  output_string h "#ifndef LT_REG_IDS_H\n#define LT_REG_IDS_H\n\n#include <stdint.h>\n\n";
  output_string h "#define LT_RK_SEM   0u\n#define LT_RK_PLAIN 1u\n#define LT_RK_WALL  2u\n";
  output_string h "#define LT_RG_NSEG  6u\n\n";
  output_string h "typedef enum {\n";
  List.iteri (fun i b -> Printf.fprintf h "    LT_RB_%-8s = %2d,\n" (up b) i) blks;
  Printf.fprintf h "    LT_RB_%-8s = %2d\n} lt_rblk_t;\n\n" "COUNT" (List.length blks);
  output_string h "typedef struct {\n    uint32_t    code;\n    uint32_t    reset;\n";
  output_string h "    uint8_t     kind;\n    const char *name;\n} lt_rgent_t;\n\n";
  output_string h "typedef struct {\n    lt_rblk_t   blk;\n    uint16_t    hwid;\n";
  output_string h "    uint8_t     maj;\n    uint8_t     min;\n    uint8_t     rev;\n";
  output_string h "    const char *file;\n";
  output_string h "    uint32_t    base[LT_RG_NSEG];\n} lt_rgblk_t;\n\n";
  output_string h "typedef struct {\n    const char *name;\n    const char *src;\n";
  output_string h "    uint32_t    nblk;\n    lt_rgblk_t  blk[LT_RB_COUNT];\n} lt_rgasic_t;\n\n";
  output_string h "extern const lt_rgasic_t lt_rg_asic[];\nextern const uint32_t    lt_rg_asicn;\n";
  output_string h "extern const char *const lt_rg_bname[];\n\n#endif\n";
  close_out h;
  let c = open_out_bin cpath in
  output_string c "/* Generated from spec/reg by gen/ltgen.ml. Do not edit. */\n";
  output_string c "/* Which blocks make an ASIC, at which versions, and where they sit. */\n\n";
  output_string c "#include \"reg_ids.h\"\n\n";
  output_string c "const char *const lt_rg_bname[] = {\n";
  List.iter (fun b -> Printf.fprintf c "    \"%s\",\n" b) blks;
  output_string c "};\n\nconst lt_rgasic_t lt_rg_asic[] = {\n";
  List.iter (fun a ->
    Printf.fprintf c "    { \"%s\", \"%s\", %uu, {\n" a.asnm a.asprov (List.length a.asblk);
    List.iter (fun b ->
      Printf.fprintf c "        { LT_RB_%s, %uu, %uu, %uu, %uu, \"%s\", { %s } },\n" (up b.abblk)
        b.abhw b.abmaj b.abmin b.abrev b.abfile
        (String.concat ", " (List.map (Printf.sprintf "0x%08Xu") b.abbase))) a.asblk;
    output_string c "    } },\n") asics;
  output_string c "};\n\nconst uint32_t lt_rg_asicn =\n    (uint32_t)(sizeof lt_rg_asic / sizeof lt_rg_asic[0]);\n";
  close_out c

(* ---- Provenance index ---- *)

(* ---- Device properties, per target, each value with its own source ---- *)

type dpv = { dvend : int; dtgt : int; dkind : int; dnm : string; dval : int; dsrc : string }

let dp_vends = [ ("amd", ["node"; "mem"; "link"]); ("tt", ["ttdev"; "ttdrv"; "ttsys"]) ]

let read_tags path =
  let on = ref false and acc = ref [] in
  List.iter (fun w ->
    match w with
    | ["```tags"] -> on := true
    | ["```"] -> on := false
    | t :: _ when !on -> acc := t :: !acc
    | _ -> ()) (lines path);
  !acc

let dpos x l =
  let rec go i = function
    | [] -> None
    | y :: _ when y = x -> Some i
    | _ :: r -> go (i + 1) r
  in go 0 l

let read_devprop path names kinds consts tags =
  let pv = ref "" and vd = ref "" and acc = ref [] in
  let value v =
    match String.index_opt v '.' with
    | Some i ->
      let tab = String.sub v 0 i and nm = String.sub v (i + 1) (String.length v - i - 1) in
      (match List.assoc_opt tab consts with
       | None -> die path (v ^ " names no table of constants")
       | Some cs ->
         (match List.assoc_opt nm cs with
          | Some n -> n
          | None -> die path (v ^ " is not a constant " ^ tab ^ " carries")))
    | None ->
      let n = knum path v in
      if n < 0 then die path (v ^ " is negative") else n in
  let source = function
    | [] -> die path "a value with no source"
    | "operator" :: _ -> die path "operator is stated at run time and is never written down"
    | ["latimer"] -> "latimer"
    | "probe" :: card :: rest ->
      if rest = [] then die path ("probe " ^ card ^ " names a card and no place in its capture")
      else if List.mem card tags then String.concat " " ("probe" :: card :: rest)
      else die path (card ^ " is a card spec/SOURCES.md does not list")
    | [t] -> die path (t ^ " names a document and no place in it")
    | t :: rest ->
      if List.mem t tags then String.concat " " (t :: rest)
      else die path (t ^ " is not a tag spec/SOURCES.md lists") in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "vendor" :: v :: _ -> vd := v
    | "isa" :: _ | "format" :: _ -> ()
    | "val" :: t :: k :: nm :: v :: src ->
      let ti = match dpos t names with
        | Some i -> i | None -> die path (t ^ " is not a target this vendor has") in
      let ki = match dpos k kinds with
        | Some i -> i | None -> die path (k ^ " is not a kind of property this vendor has") in
      if List.exists (fun x -> x.dtgt = ti && x.dkind = ki && x.dnm = nm) !acc then
        die path (t ^ " states " ^ k ^ " " ^ nm ^ " twice");
      acc := { dvend = 0; dtgt = ti; dkind = ki; dnm = nm; dval = value v;
               dsrc = source src } :: !acc
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  if !pv = "" then die path "no source line; every format states where it came from";
  (!pv, !vd, List.rev !acc)

let emit_devp hpath cpath rows =
  let h = open_out_bin hpath in
  output_string h "/* Generated from spec/kfd/node.spec and spec/tt/prop.spec by gen/ltgen.ml. Do not edit. */\n";
  output_string h "/* Every value a presented target carries, and where it was read. */\n\n";
  output_string h "#ifndef LT_DEVP_IDS_H\n#define LT_DEVP_IDS_H\n\n#include <stdint.h>\n\n";
  List.iteri (fun i (v, _) ->
    Printf.fprintf h "#define LT_DPV_%-6s %uu\n" (String.uppercase_ascii v) i) dp_vends;
  output_string h "\n";
  List.iteri (fun i k ->
    Printf.fprintf h "#define LT_DP_%-6s %uu\n" (String.uppercase_ascii k) i)
    (List.concat_map snd dp_vends);
  Printf.fprintf h "#define LT_DP_COUNT  %uu\n" (List.length (List.concat_map snd dp_vends));
  output_string h "\ntypedef struct {\n    const char *name;\n    const char *src;\n    uint64_t    val;\n    uint32_t    vend;\n    uint32_t    tgt;\n    uint32_t    kind;\n    uint32_t    pad;\n} lt_dpv_t;\n";
  output_string h "\nextern const lt_dpv_t lt_dpv[];\nextern const uint32_t lt_dpvn;\n\n#endif\n";
  close_out h;
  let c = open_out_bin cpath in
  output_string c "/* Generated from spec/kfd/node.spec and spec/tt/prop.spec by gen/ltgen.ml. Do not edit. */\n";
  output_string c "/* The values, each carrying its source into the binary. */\n\n";
  Printf.fprintf c "#include \"%s\"\n\nconst lt_dpv_t lt_dpv[] = {\n" (Filename.basename hpath);
  List.iter (fun r ->
    Printf.fprintf c "    { \"%s\", \"%s\", %dull, %uu, %uu, %uu, 0u },\n"
      r.dnm r.dsrc r.dval r.dvend r.dtgt r.dkind) rows;
  output_string c "};\n\nconst uint32_t lt_dpvn = (uint32_t)(sizeof lt_dpv / sizeof lt_dpv[0]);\n";
  close_out c

let emit_prov path rows =
  let c = open_out_bin path in
  output_string c "/* Generated from every source directive in spec/ by gen/ltgen.ml. Do not edit. */
/* What this build believes, and who told it. */

";
  output_string c "#include \"lt_abd.h\"

";
  output_string c "const lt_pent_t lt_prov[] = {
";
  List.iter (fun (isa, tab, src) ->
    Printf.fprintf c "    { %-7s %-12s %s },
"
      ("\"" ^ isa ^ "\",") ("\"" ^ tab ^ "\",") ("\"" ^ src ^ "\"")) rows;
  output_string c "};

";
  output_string c "const uint32_t lt_provn =
    (uint32_t)(sizeof lt_prov / sizeof lt_prov[0]);
";
  close_out c

let read_events path =
  let pv = ref "" and cls = ref [] and acc = ref [] in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "format" :: _ -> ()
    | "class" :: c :: _ ->
      if List.mem c !cls then die path ("class " ^ c ^ " is declared twice");
      if List.length !cls >= 32 then die path "more than 32 classes";
      cls := !cls @ [c]
    | "event" :: n :: nm :: c :: rest ->
      let v = try int_of_string n with _ -> die path ("event " ^ n ^ " is not a number") in
      if v <= 0 || v > 65535 then die path ("event " ^ n ^ " is out of range");
      if not (List.mem c !cls) then die path ("event " ^ nm ^ " names undeclared class " ^ c);
      if rest = [] then die path ("event " ^ n ^ " has no text");
      acc := (v, nm, c, String.concat " " rest) :: !acc
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  if !pv = "" then die path "no source line; every format states where it came from";
  if !cls = [] then die path "no class line";
  let l = List.rev !acc in
  List.iter (fun (v, nm, _, _) ->
    List.iter (fun (w, mm, _, _) ->
      if v = w && nm <> mm then
        die path (Printf.sprintf "event %d is claimed by %s and %s" v nm mm);
      if nm = mm && v <> w then
        die path (Printf.sprintf "%s is event %d and event %d" nm v w)) l) l;
  (!pv, !cls, l)

let emit_events hpath cpath prov cls evs =
  let h = open_out_bin hpath in
  output_string h "/* Generated from spec/obs/events.spec by gen/ltgen.ml. Do not edit. */\n/* Every byte came from somewhere, and not from you. */\n\n";
  output_string h "#ifndef LT_OBS_IDS_H\n#define LT_OBS_IDS_H\n\n";
  List.iteri (fun i c ->
    Printf.fprintf h "#define LT_OC_%-8s %6uu\n" (String.uppercase_ascii c) (1 lsl i)) cls;
  Printf.fprintf h "#define LT_OC_%-8s %6uu\n\n" "ALL" ((1 lsl List.length cls) - 1);
  List.iter (fun (v, nm, _, _) ->
    Printf.fprintf h "#define LT_O_%-8s %6uu\n" (String.uppercase_ascii nm) v) evs;
  output_string h "\n#endif\n";
  close_out h;
  let c = open_out_bin cpath in
  output_string c "/* Generated from spec/obs/events.spec by gen/ltgen.ml. Do not edit. */\n/* Read only, in the moral sense. */\n\n";
  output_string c "#include \"lt_obs.h\"\n\n";
  output_string c "const lt_omsg_t lt_obs_ev[] = {\n";
  List.iter (fun (v, nm, cl, t) ->
    Printf.fprintf c "    { %3uu, LT_OC_%-5s %-10s %s },\n" v
      (String.uppercase_ascii cl ^ ",") ("\"" ^ nm ^ "\",") ("\"" ^ t ^ "\"")) evs;
  output_string c "};\n\n";
  output_string c "const uint32_t lt_obs_evn =\n    (uint32_t)(sizeof lt_obs_ev / sizeof lt_obs_ev[0]);\n\n";
  Printf.fprintf c "const char *const lt_obs_src = \"%s\";\n" prov;
  close_out c

(* ---- The environment: a level, the optimisations under it, and the knobs ---- *)

let read_cfg path =
  let pv = ref "" and opts = ref [] and knbs = ref [] and lvs = ref [] in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "format" :: _ -> ()
    | "level" :: n :: rest ->
      let v = try int_of_string n with _ -> die path ("level " ^ n ^ " is not a number") in
      if v <> List.length !lvs then
        die path (Printf.sprintf "level %d arrives where level %d was wanted" v
                    (List.length !lvs));
      if v >= 4 then die path "there are four levels, nought to three";
      if rest = [] then die path ("level " ^ n ^ " says nothing about itself");
      lvs := !lvs @ [String.concat " " rest]
    | "opt" :: n :: nm :: lv :: rest ->
      let v = try int_of_string n with _ -> die path ("opt " ^ n ^ " is not a number") in
      let l = try int_of_string lv with _ -> die path (nm ^ " is at level " ^ lv ^ ", which is not a number") in
      if v <= 0 || v > 65535 then die path ("opt " ^ n ^ " is out of range");
      if l < 1 || l > 3 then die path (nm ^ " is at level " ^ lv ^ ", and there are three");
      if String.length nm > 8 then die path (nm ^ " is longer than eight characters");
      if rest = [] then die path ("opt " ^ nm ^ " has no text");
      if List.length !opts >= 32 then die path "more optimisations than the mask has bits";
      opts := (v, nm, l, ref "", ref "", ref "", ref 0, ref "", String.concat " " rest) :: !opts
    | "optin" :: _ ->
      (match !opts with
       | (_, _, _, _, _, _, oi, _, _) :: _ -> oi := 1
       | [] -> die path "an optin line before any optimisation")
    | "need" :: p :: _ ->
      (match !opts with
       | (_, nm, _, _, _, _, _, nd, _) :: _ ->
         if !nd <> "" then die path (nm ^ " needs two things");
         nd := p
       | [] -> die path "a need line before any optimisation")
    | "model" :: p :: _ ->
      (match !opts with
       | (_, nm, l, m, _, r, _, _, _) :: _ ->
         if l <> 2 then die path (nm ^ " names a model and is not at level two");
         if !m <> "" then die path (nm ^ " names two models");
         if !r <> "" then die path (nm ^ " names a model and the runners, and it owes one");
         if not (Sys.file_exists p) then
           die path (nm ^ " says " ^ p ^ " licenses it and that file is not here");
         m := p
       | [] -> die path "a model line before any optimisation")
    | "runners" :: rest ->
      if rest = [] then die path "a runners line that names no runner";
      (match !opts with
       | (_, nm, l, m, _, r, _, _, _) :: _ ->
         if l <> 2 then die path (nm ^ " names the runners and is not at level two");
         if !r <> "" then die path (nm ^ " names the runners twice");
         if !m <> "" then die path (nm ^ " names a model and the runners, and it owes one");
         List.iter (fun x ->
           if not (List.mem x ["ltx"; "ltrt"; "ltblas"; "spvd"]) then
             die path (nm ^ " names " ^ x ^ ", which is not a differential runner")) rest;
         r := String.concat " " rest
       | [] -> die path "a runners line before any optimisation")
    | "bound" :: rest ->
      if rest = [] then die path "a bound line that states no bound";
      (match !opts with
       | (_, nm, l, _, b, _, _, _, _) :: _ ->
         if l <> 3 then die path (nm ^ " states a bound and is not at level three");
         if !b <> "" then die path (nm ^ " states two bounds");
         b := String.concat " " rest
       | [] -> die path "a bound line before any optimisation")
    | "knob" :: n :: nm :: rest ->
      let v = try int_of_string n with _ -> die path ("knob " ^ n ^ " is not a number") in
      if v <= 0 || v > 65535 then die path ("knob " ^ n ^ " is out of range");
      if rest = [] then die path ("knob " ^ nm ^ " has no text");
      if String.length nm < 4 || String.sub nm 0 3 <> "LT_" then
        die path (nm ^ " is a knob and does not begin LT_");
      knbs := (v, nm, String.concat " " rest) :: !knbs
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  if !pv = "" then die path "no source line; every format states where it came from";
  if List.length !lvs <> 4 then
    die path "the four levels are not all stated, and a level is what an optimisation owes";
  if !opts = [] then die path "no optimisation, so the check has nothing to run";
  let o = List.rev !opts and k = List.rev !knbs in
  List.iter (fun (_, nm, l, m, b, r, _, nd, _) ->
    if l = 2 && !m = "" && !r = "" then
      die path (nm ^ " is at level two and names neither a model nor the runners");
    if l = 3 && !b = "" then
      die path (nm ^ " is at level three and states no bound");
    if !nd <> "" && not (List.exists (fun (_, x, _, _, _, _, _, _, _) -> x = !nd) o) then
      die path (nm ^ " needs " ^ !nd ^ ", which is not an optimisation")) o;
  let ids = List.map (fun (v, nm, _, _, _, _, _, _, _) -> (v, nm)) o
            @ List.map (fun (v, nm, _) -> (v, nm)) k in
  List.iter (fun (v, nm) ->
    List.iter (fun (w, mm) ->
      if v = w && nm <> mm then
        die path (Printf.sprintf "%d is claimed by %s and %s" v nm mm);
      if nm = mm && v <> w then
        die path (Printf.sprintf "%s is %d and %d" nm v w)) ids) ids;
  (!pv, !lvs, o, k)

let cfg_stem nm =
  let u = String.uppercase_ascii nm in
  if String.length u > 3 && String.sub u 0 3 = "LT_" then
    String.sub u 3 (String.length u - 3)
  else u

let emit_cfg hpath cpath prov lvs opts knbs =
  let bit i = 1 lsl i in
  let h = open_out_bin hpath in
  output_string h "/* Generated from spec/cfg/flags.spec by gen/ltgen.ml. Do not edit. */\n/* The switches, and what each one owes. */\n\n";
  output_string h "#ifndef LT_CFG_IDS_H\n#define LT_CFG_IDS_H\n\n";
  List.iteri (fun i (_, nm, _, _, _, _, _, _, _) ->
    Printf.fprintf h "#define LT_OF_%-8s 0x%08Xu\n" (cfg_stem nm) (bit i)) opts;
  Printf.fprintf h "#define LT_OF_%-8s %10uu\n\n" "COUNT" (List.length opts);
  List.iteri (fun i (_, nm, _) ->
    Printf.fprintf h "#define LT_CV_%-8s %10uu\n" (cfg_stem nm) i) knbs;
  Printf.fprintf h "#define LT_CV_%-8s %10uu\n" "COUNT" (List.length knbs);
  output_string h "\n#endif\n";
  close_out h;
  let c = open_out_bin cpath in
  output_string c "/* Generated from spec/cfg/flags.spec by gen/ltgen.ml. Do not edit. */\n/* A level is a promise, and the promise is written here. */\n\n";
  output_string c "#include \"lt_cfg.h\"\n\n";
  let bitof nm =
    let r = ref 0 in
    List.iteri (fun i (_, x, _, _, _, _, _, _, _) -> if x = nm then r := bit i) opts;
    !r in
  output_string c "const lt_cflg_t lt_cfg_opt[] = {\n";
  List.iteri (fun i (v, nm, l, m, b, r, oi, nd, t) ->
    Printf.fprintf c "    { %3uu, %-10s %uu, 0x%08Xu, 0x%08Xu, %uu,\n      %s\n      %s\n      %s\n      %s },\n"
      v ("\"" ^ nm ^ "\",") l (bit i) (if !nd = "" then 0 else bitof !nd) !oi
      ("\"" ^ !m ^ "\",") ("\"" ^ !b ^ "\",")
      ("\"" ^ !r ^ "\",") ("\"" ^ t ^ "\"")) opts;
  output_string c "};\n\n";
  output_string c "const uint32_t lt_cfg_optn =\n    (uint32_t)(sizeof lt_cfg_opt / sizeof lt_cfg_opt[0]);\n\n";
  let allm = ref 0 in
  List.iteri (fun i _ -> allm := !allm lor (bit i)) opts;
  Printf.fprintf c "const uint32_t lt_cfg_all = 0x%08Xu;\n\n" !allm;
  output_string c "const uint32_t lt_cfg_lvl[LT_CFG_NLVL] = {\n";
  for l = 0 to 3 do
    let m = ref 0 in
    List.iteri (fun i (_, _, ol, _, _, _, oi, _, _) ->
      if ol <= l && !oi = 0 then m := !m lor (bit i)) opts;
    Printf.fprintf c "    0x%08Xu,\n" !m
  done;
  output_string c "};\n\n";
  output_string c "const char *const lt_cfg_lvlt[LT_CFG_NLVL] = {\n";
  List.iter (fun t -> Printf.fprintf c "    %s,\n" ("\"" ^ t ^ "\"")) lvs;
  output_string c "};\n\n";
  output_string c "const lt_cknb_t lt_cfg_knb[] = {\n";
  List.iter (fun (v, nm, t) ->
    Printf.fprintf c "    { %3uu, %s\n      %s },\n" v ("\"" ^ nm ^ "\",")
      ("\"" ^ t ^ "\"")) knbs;
  output_string c "};\n\n";
  output_string c "const uint32_t lt_cfg_knbn =\n    (uint32_t)(sizeof lt_cfg_knb / sizeof lt_cfg_knb[0]);\n\n";
  Printf.fprintf c "const char *const lt_cfg_src = \"%s\";\n" prov;
  close_out c

let read_subst path =
  let pv = ref "" and acc = ref [] in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "format" :: _ -> ()
    | "subst" :: c :: k :: st :: _ ->
      let live = match st with
        | "live" -> 1
        | "hole" -> 0
        | _      -> die path ("subst " ^ c ^ " is " ^ st ^ ", not live or hole") in
      if List.exists (fun (d, _, _) -> d = c) !acc then
        die path ("subst " ^ c ^ " is claimed twice");
      acc := (c, k, live) :: !acc
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  if !pv = "" then die path "no source line; every format states where it came from";
  (!pv, List.rev !acc)

let emit_subst hpath cpath prov subs =
  let h = open_out_bin hpath in
  output_string h "/* Generated from spec/blas/subst.spec by gen/ltgen.ml. Do not edit. */\n/* What was answered, not what was translated. */\n\n";
  output_string h "#ifndef LT_BLAS_SUB_H\n#define LT_BLAS_SUB_H\n\n";
  output_string h "#include <stdint.h>\n\n";
  output_string h "typedef struct {\n    const char *call;\n    const char *kern;\n    uint8_t     live;\n} lt_bsub_t;\n\n";
  output_string h "extern const lt_bsub_t    lt_blas_sub[];\nextern const uint32_t     lt_blas_subn;\nextern const char *const  lt_blas_src;\n\n#endif\n";
  close_out h;
  let c = open_out_bin cpath in
  output_string c "/* Generated from spec/blas/subst.spec by gen/ltgen.ml. Do not edit. */\n/* Regenerated wholesale, so nothing you add here lasts. */\n\n";
  output_string c "#include \"blas_sub.h\"\n\n";
  output_string c "const lt_bsub_t lt_blas_sub[] = {\n";
  List.iter (fun (cl, k, lv) ->
    Printf.fprintf c "    { %-30s %-10s %uu },\n"
      ("\"" ^ cl ^ "\",") ("\"" ^ k ^ "\",") lv) subs;
  output_string c "};\n\n";
  output_string c "const uint32_t lt_blas_subn =\n    (uint32_t)(sizeof lt_blas_sub / sizeof lt_blas_sub[0]);\n\n";
  Printf.fprintf c "const char *const lt_blas_src = \"%s\";\n" prov;
  close_out c

let read_sregs path srs =
  let pv = ref "" and acc = ref [] in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "format" :: _ -> ()
    | "sreg" :: g :: "->" :: r :: _ ->
      if not (List.mem r srs) then die path ("unknown special register " ^ r);
      acc := (g, r) :: !acc
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  if !pv = "" then die path "no source line";
  (!pv, List.rev !acc)

(* ---- Kernel argument kinds ---- *)

let kkname = function
  | "buffer"  -> "LT_KK_PTR"
  | "value"   -> "LT_KK_VAL"
  | "runtime" -> "LT_KK_HID"
  | k         -> "?" ^ k

let read_kinds path =
  let pv = ref "" and acc = ref [] in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "format" :: _ -> ()
    | "kind" :: g :: "->" :: r :: _ ->
      let c = kkname r in
      if String.length c > 0 && c.[0] = '?' then
        die path ("unknown argument kind " ^ r);
      if List.mem_assoc g !acc then die path (g ^ " is claimed twice");
      acc := (g, c) :: !acc
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  if !pv = "" then die path "no source line";
  (!pv, List.rev !acc)

let emit_kinds path spec prov pairs =
  let out = open_out_bin path in
  Printf.fprintf out "/* Generated from %s by gen/ltgen.ml. Do not edit. */\n/* Guessing a kind is how a harness starts lying. */\n\n" spec;
  output_string out "#include \"lt_gcn.h\"\n\n";
  output_string out "const lt_gkind_t lt_gcn_kind[] = {\n";
  List.iter (fun (g, c) ->
    Printf.fprintf out "    { %-24s %s },\n" ("\"" ^ g ^ "\",") c) pairs;
  output_string out "};\n\n";
  output_string out "const uint32_t lt_gcn_kindn =\n    (uint32_t)(sizeof lt_gcn_kind / sizeof lt_gcn_kind[0]);\n\n";
  Printf.fprintf out "const char *const lt_gcn_ksrc = \"%s\";\n" prov;
  close_out out

(* ---- AMDGCN wait counters ---- *)

type gwctr = { wcn : string; wcsp : span }
type gwfd  = { wff : string; wfk : string; wfc : string; wfo : string;
               wfw : string; wfsp : span }
type gwwt  = { wwn : string; wwc : string; wwb : int list; wws : bool;
               wwsp : span }

let gwkind path = function
  | "ret"   -> "LT_GW_RET"
  | "noret" -> "LT_GW_NORET"
  | "any"   -> "LT_GW_ANY"
  | k       -> die path (k ^ " is not a feed kind")

let gword path = function
  | "in"  -> "0u"
  | "out" -> "1u"
  | o     -> die path (o ^ " is not an order, in or out")

let gwwgt path = function
  | "one"   -> "0u"
  | "dword" -> "1u"
  | w       -> die path (w ^ " is not a weight, one or dword")

let gwbits path n ws =
  let rec go acc = function
    | "sgpr" :: r       -> (List.rev acc, true, r)
    | ("in" :: _) as r  -> (List.rev acc, false, r)
    | x :: r ->
      (match int_of_string_opt x with
       | Some b when b >= 0 && b < 16 -> go (b :: acc) r
       | _ -> die path (n ^ ": " ^ x ^ " is not a bit of a 16-bit count"))
    | [] -> (List.rev acc, false, [])
  in
  let (bs, sg, r) = go [] ws in
  (match bs with
   | [ a; b ] | [ a; b; _; _ ] when a <= b -> ()
   | _ -> die path (n ^ " wants one or two lo hi pairs"));
  (match bs with
   | [ _; _; c; d ] when c > d -> die path (n ^ " has a piece the wrong way round")
   | _ -> ());
  (bs, sg, r)

let read_gcnwait path =
  let cs = ref [] and fs = ref [] and ws = ref [] in
  List.iter (fun w ->
    match w with
    | "isa" :: _ | "format" :: _ -> ()
    | "ctr" :: c :: rest ->
      if List.exists (fun x -> x.wcn = c) !cs then die path (c ^ " is counted twice");
      cs := { wcn = c; wcsp = span_of path rest } :: !cs
    | "feed" :: f :: k :: c :: o :: g :: rest ->
      ignore (gwkind path k); ignore (gword path o); ignore (gwwgt path g);
      fs := { wff = f; wfk = k; wfc = c; wfo = o; wfw = g;
              wfsp = span_of path rest } :: !fs
    | "wait" :: n :: c :: rest ->
      let (bs, sg, r) = gwbits path n rest in
      ws := { wwn = n; wwc = c; wwb = bs; wws = sg; wwsp = span_of path r } :: !ws
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  if !cs = [] then die path "no ctr lines";
  if !fs = [] then die path "no feed lines";
  if !ws = [] then die path "no wait lines";
  (List.rev !cs, List.rev !fs, List.rev !ws)

let gwcheck path tgts cs fs ws =
  let ctr c = match List.find_opt (fun x -> x.wcn = c) cs with
    | Some x -> x
    | None   -> die path (c ^ " is not a counter") in
  let covers what c sp =
    let x = ctr c in
    List.iteri (fun i _ ->
      if within tgts i sp && not (within tgts i x.wcsp) then
        die path (what ^ " uses " ^ c ^ " where it is not counted")) tgts in
  List.iter (fun f -> covers ("feed " ^ f.wff ^ " " ^ f.wfk) f.wfc f.wfsp) fs;
  List.iter (fun w -> covers ("wait " ^ w.wwn) w.wwc w.wwsp) ws;
  List.iteri (fun i _ ->
    let here = List.filter (fun f -> within tgts i f.wfsp) fs in
    List.iter (fun f ->
      List.iter (fun g ->
        if f != g && f.wff = g.wff && f.wfc = g.wfc
           && (f.wfk = g.wfk || f.wfk = "any" || g.wfk = "any") then
          die path ("feed " ^ f.wff ^ " reaches " ^ f.wfc ^ " twice")) here) here) tgts

let emit_gcnwait cpath tgts cs fs ws =
  let c = open_out_bin cpath in
  let last = match List.rev tgts with t :: _ -> t.tname | [] -> "" in
  let lo s = cname (if s.slo = "" then (List.hd tgts).tname else s.slo) in
  let hi s = cname (if s.shi = "" then last else s.shi) in
  let ci n =
    let rec go i = function
      | [] -> die "spec/gcn/wait.spec" (n ^ " is not a counter")
      | x :: _ when x.wcn = n -> i
      | _ :: r -> go (i + 1) r in go 0 cs in
  output_string c "/* Generated from spec/gcn/wait.spec by gen/ltgen.ml. Do not edit. */\n\n";
  output_string c "#include \"lt_gcn.h\"\n\n";
  output_string c "const lt_gctr_t lt_gcn_ctr[] = {\n";
  List.iter (fun x ->
    Printf.fprintf c "    { %-10s %-14s %s },\n"
      ("\"" ^ x.wcn ^ "\",") (lo x.wcsp ^ ",") (hi x.wcsp)) cs;
  output_string c "};\n\nconst uint32_t lt_gcn_ctrn =\n    (uint32_t)(sizeof lt_gcn_ctr / sizeof lt_gcn_ctr[0]);\n\n";
  output_string c "const lt_gfeed_t lt_gcn_feed[] = {\n";
  List.iter (fun f ->
    Printf.fprintf c "    { %-10s %-12s %2du, %s, %s, %-14s %s },\n"
      ("\"" ^ f.wff ^ "\",") (gwkind "" f.wfk ^ ",") (ci f.wfc)
      (gword "" f.wfo) (gwwgt "" f.wfw) (lo f.wfsp ^ ",") (hi f.wfsp)) fs;
  output_string c "};\n\nconst uint32_t lt_gcn_feedn =\n    (uint32_t)(sizeof lt_gcn_feed / sizeof lt_gcn_feed[0]);\n\n";
  output_string c "const lt_gwait_t lt_gcn_wait[] = {\n";
  List.iter (fun w ->
    let (a, b, d, e) = match w.wwb with
      | [ a; b ]       -> (a, b, 255, 255)
      | [ a; b; d; e ] -> (a, b, d, e)
      | _              -> (0, 0, 255, 255) in
    Printf.fprintf c "    { %-25s %2du, %2du, %2du, %3du, %3du, %du, %-14s %s },\n"
      ("\"" ^ w.wwn ^ "\",") (ci w.wwc) a b d e (if w.wws then 1 else 0)
      (lo w.wwsp ^ ",") (hi w.wwsp)) ws;
  output_string c "};\n\nconst uint32_t lt_gcn_waitn =\n    (uint32_t)(sizeof lt_gcn_wait / sizeof lt_gcn_wait[0]);\n";
  close_out c

(* ---- AMDGCN source operand values ---- *)

type onm = { onv : int; ontxt : string; onspan : span }

let read_opnd path =
  let pv = ref "" in
  let lit = ref [] and sg = ref [] and vb = ref [] and vg = ref [] in
  let nms = ref [] in
  let num k r = (int_of_string k, span_of path r) in
  List.iter (fun w ->
    match w with
    | "isa" :: _ | "format" :: _ -> ()
    | "source" :: s :: _   -> pv := s
    | "lit"   :: n :: r    -> lit := num n r :: !lit
    | "sgpr"  :: n :: r    -> sg  := num n r :: !sg
    | "vbase" :: n :: r    -> vb  := num n r :: !vb
    | "vgpr"  :: n :: r    -> vg  := num n r :: !vg
    | "name"  :: n :: t :: r ->
      nms := { onv = int_of_string n; ontxt = t; onspan = span_of path r } :: !nms
    | w :: _ -> die path ("unexpected directive " ^ w)
    | []     -> ()) (lines path);
  if !pv = "" then die path "no source line";
  if !lit = [] || !sg = [] || !vb = [] || !vg = [] then
    die path "a target file has no lit, sgpr, vbase or vgpr line";
  (!pv, List.rev !lit, List.rev !sg, List.rev !vb, List.rev !vg, List.rev !nms)

let at_tgt path what tgts t rows =
  match List.filter (fun (_, s) -> within tgts t s) rows with
  | [ (v, _) ] -> v
  | []         -> die path (what ^ " says nothing about target " ^ string_of_int t)
  | _          -> die path (what ^ " says two things about target " ^ string_of_int t)

let emit_opnd path spec prov tgts lit sg vb vg nms =
  let nt = List.length tgts in
  let out = open_out_bin path in
  Printf.fprintf out "/* Generated from %s by gen/ltgen.ml. Do not edit. */\n/* Ask llvm-mc, not the last person who remembered. */\n\n" spec;
  output_string out "#include \"lt_gcn.h\"\n\n";
  output_string out "const char *const lt_gcn_tnm[] = {\n    \"unknown\",\n";
  List.iter (fun t -> Printf.fprintf out "    \"%s\",\n" t.tname) tgts;
  output_string out "};\n\n";
  output_string out "const lt_gopr_t lt_gcn_opr[] = {\n";
  output_string out "    {   0u,   0u,   0u,   0u },\n";
  List.iteri (fun t g ->
    Printf.fprintf out "    { %3du, %3du, %3du, %3du },  /* %s */\n"
      (at_tgt spec "lit" tgts t lit) (at_tgt spec "sgpr" tgts t sg)
      (at_tgt spec "vbase" tgts t vb) (at_tgt spec "vgpr" tgts t vg)
      g.tname) tgts;
  output_string out "};\n\n";
  output_string out "const lt_gonm_t lt_gcn_onm[] = {\n";
  List.iter (fun n ->
    let lo = if n.onspan.slo = "" then List.nth tgts 0 else
        (match idx_of tgts n.onspan.slo with
         | Some i -> List.nth tgts i
         | None   -> die spec ("unknown target " ^ n.onspan.slo)) in
    let hi = if n.onspan.shi = "" then List.nth tgts (nt - 1) else
        (match idx_of tgts n.onspan.shi with
         | Some i -> List.nth tgts i
         | None   -> die spec ("unknown target " ^ n.onspan.shi)) in
    Printf.fprintf out "    { %3du, %-14s %-14s %s },\n"
      n.onv (cname lo.tname ^ ",") (cname hi.tname ^ ",")
      ("\"" ^ n.ontxt ^ "\"")) nms;
  output_string out "};\n\n";
  output_string out "const uint32_t lt_gcn_onmn =\n    (uint32_t)(sizeof lt_gcn_onm / sizeof lt_gcn_onm[0]);\n\n";
  Printf.fprintf out "const char *const lt_gcn_osrc = \"%s\";\n" prov;
  close_out out

let emit_sregs path prov pairs =
  let out = open_out_bin path in
  Printf.fprintf out "/* Generated from %s by gen/ltgen.ml. Do not edit. */\n/* Somewhere a spec file is doing the real work. */\n\n" path;
  output_string out "#include \"lt_ptx.h\"\n\n";
  output_string out "const lt_psr_t lt_ptx_sreg[] = {\n";
  List.iter (fun (g, r) ->
    Printf.fprintf out "    { %-12s %s },\n" ("\"" ^ g ^ "\",") (isrname r)) pairs;
  output_string out "};\n\n";
  output_string out "const uint32_t lt_ptx_sregn =\n    (uint32_t)(sizeof lt_ptx_sreg / sizeof lt_ptx_sreg[0]);\n\n";
  Printf.fprintf out "const char *const lt_ptx_srsrc = \"%s\";\n" prov;
  close_out out

let emit_lower path spec hdr pfx prov rules ign fcn fids =
  if List.length fids > 480 then
    die spec "more fields than the operand bands in include/lt_ir.h hold";
  let out = open_out_bin path in
  Printf.fprintf out "/* Generated from %s by gen/ltgen.ml. Do not edit. */\n/* The generator does not negotiate. */\n\n" spec;
  Printf.fprintf out "#include \"%s\"\n#include \"why_ids.h\"\n\n" hdr;

  Printf.fprintf out "const char *const lt_%s_imod[] = {\n" pfx;
  List.iter (fun m -> Printf.fprintf out "    \"%s\",\n" m) ign;
  if ign = [] then output_string out "    \"\",\n";
  output_string out "};\n\n";
  Printf.fprintf out "const uint32_t lt_%s_imodn = %uu;\n\n" pfx (List.length ign);

  Printf.fprintf out "const lt_lstep_t lt_%s_lstep[] = {\n" pfx;
  List.iter (fun r ->
    List.iter (fun s ->
      let a = List.map (larg_of path fcn fids) s.sargs in
      let n = List.length a in
      let pad = List.init (5 - n) (fun _ -> "LT_LA_NONE") in
      let m = if s.smode = "" then "0" else s.smode in
      Printf.fprintf out "    { %-16s { %-46s }, %uu, %-14s %s },\n"
        (ircname s.sop ^ ",") (String.concat ", " (a @ pad)) n (m ^ ",")
        s.sty) r.lsteps) rules;
  output_string out "};\n\n";

  Printf.fprintf out "const lt_lrule_t lt_%s_lrule[] = {\n" pfx;
  let k = ref 0 in
  List.iter (fun r ->
    let n = List.length r.lsteps in
    let m = if r.lmod = "" then "NULL," else "\"" ^ r.lmod ^ "\"," in
    let (wf, wo) =
      if r.lwo = "" then ("0", "LT_LW_NONE")
      else match fid_of fids r.lwf with
        | Some _ -> (fcn r.lwf, r.lwo)
        | None   -> die path ("when names no field " ^ r.lwf) in
    Printf.fprintf out "    { %-24s %-7s %-13s %-12s %3uu, %uu, %s, %s, %s, %-14s %-11s %uu, %uu },\n"
      ("\"" ^ r.lbase ^ "\",") m (r.lty ^ ",") (r.lity ^ ",") !k n r.lwhy r.llo r.lhi
      (wf ^ ",") (wo ^ ",") r.lwv (if r.lfmt then 1 else 0);
    k := !k + n) rules;
  output_string out "};\n\n";
  Printf.fprintf out "const uint32_t lt_%s_lrulen =\n    (uint32_t)(sizeof lt_%s_lrule / sizeof lt_%s_lrule[0]);\n\n" pfx pfx pfx;
  Printf.fprintf out "const char *const lt_%s_lsrc = \"%s\";\n" pfx prov;
  close_out out

(* ---- Tensix ---- *)

type tfld = { tfn : string; tlo : int; thi : int }
type tins = { tmn : string; top : int; tonly : bool; tflds : tfld list }
type tarch = { aname : string; anote : string }

let tmaxf = 16

let read_archs path =
  lines path
  |> List.filter_map (function
       | "arch" :: n :: rest -> Some { aname = n; anote = String.concat " " rest }
       | "arch" :: []        -> die path "arch with no name"
       | w :: _              -> die path ("unexpected directive " ^ w)
       | []                  -> None)

let tcname a = "LT_T_" ^ String.uppercase_ascii a

let tfield path cur n r =
  let (hi, lo) = bits path r in
  match cur with
  | None -> die path ("field " ^ n ^ " outside an insn")
  | Some i ->
    if hi < lo || hi > 23 then
      die path (i.tmn ^ " field " ^ n ^ " lies outside 23:0");
    let m = ((1 lsl (hi - lo + 1)) - 1) lsl lo in
    List.iter (fun f ->
      let fm = ((1 lsl (f.thi - f.tlo + 1)) - 1) lsl f.tlo in
      if m land fm <> 0 then
        die path (i.tmn ^ " fields " ^ n ^ " and " ^ f.tfn ^ " overlap")) i.tflds;
    if List.length i.tflds >= tmaxf then
      die path (i.tmn ^ " has more than " ^ string_of_int tmaxf ^ " fields");
    Some { i with tflds = { tfn = n; tlo = lo; thi = hi } :: i.tflds }

let tinsn path name rest =
  let op = ref (-1) and only = ref false in
  List.iter (fun a ->
    if String.length a > 3 && String.sub a 0 3 = "op=" then
      op := int_of_string (String.sub a 3 (String.length a - 3))
    else if a = "only" then only := true
    else die path ("unexpected token " ^ a)) rest;
  if !op < 0 || !op > 255 then die path (name ^ " needs op= within 0..255");
  Some { tmn = name; top = !op; tonly = !only; tflds = [] }

let read_ttx path =
  let arch = ref "" and pv = ref "" and acc = ref [] and cur = ref None in
  let flush () =
    (match !cur with
     | Some i -> acc := { i with tflds = List.rev i.tflds } :: !acc
     | None   -> ());
    cur := None in
  List.iter (fun w ->
    match w with
    | "arch" :: a :: _   -> arch := a
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "width" :: _ -> ()
    | "field" :: "op" :: r :: _ ->
      if bits path r <> (31, 24) then die path "the opcode byte is 31:24"
    | "field" :: n :: r :: _ -> cur := tfield path !cur n r
    | "insn" :: name :: rest -> flush (); cur := tinsn path name rest
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  flush ();
  if !arch = "" then die path "no arch line";
  if !pv = "" then die path "no source line; every format states where it came from";
  (!arch, !pv, path, List.rev !acc)

let tfcname n = "LT_TN_" ^ String.uppercase_ascii n

let tlowf path specs =
  let all = List.concat_map (fun (_, _, _, ins) ->
    List.concat_map (fun i -> List.map (fun f -> f.tfn) i.tflds) ins) specs in
  let acc = ref [] in
  List.iter (List.iter (fun tk ->
    let tk = if tk <> "" && tk.[String.length tk - 1] = ','
             then String.sub tk 0 (String.length tk - 1) else tk in
    let n = String.length tk in
    if n > 1 && tk.[0] = '%' then begin
      let f = String.sub tk 1 (n - 1) in
      if List.mem f all && not (List.mem f !acc) then acc := f :: !acc
    end)) (lines path);
  List.sort compare !acc

let emit_tfld path ids =
  let out = open_out_bin path in
  Printf.fprintf out
    "/* Generated from the fields spec/ttx/lower.spec names, by gen/ltgen.ml. Do not edit. */\n/* The spec is upstairs. */\n\n";
  output_string out "#ifndef LT_TTX_FLD_H\n#define LT_TTX_FLD_H\n\ntypedef enum {\n";
  List.iter (fun n -> Printf.fprintf out "    %s,\n" (tfcname n)) ids;
  output_string out "    LT_TN_COUNT\n} lt_tfid_t;\n\n#endif\n";
  close_out out

(* Every instruction that lowers to a fence must be priced at every target it
   decodes on, or a target arriving later inherits a weak fence in silence. *)

let gmcheck path tgts fmts rules rs =
  let fenced = List.sort_uniq compare
      (List.filter_map (fun r ->
        if List.exists (fun s -> s.sop = "fence") r.lsteps
        then Some r.lbase else None) rules) in
  let at n t =
    List.exists (fun f ->
      List.exists (fun i ->
        i.mnem = n && within tgts t { slo = i.lo; shi = i.hi }) f.ins) fmts in
  let rows n t =
    List.filter (fun r -> r.gmn = n && within tgts t r.gmsp) rs in
  List.iter (fun r ->
    if not (List.mem r.gmn fenced) then
      die path (r.gmn ^ " does not lower to a fence")) rs;
  List.iter (fun n ->
    List.iteri (fun t _ ->
      if at n t then
        match List.map (fun r -> r.gmb) (rows n t) with
        | [ "any" ] -> ()
        | l when List.sort compare l = [ "none"; "sc0"; "sc0sc1"; "sc1" ] -> ()
        | [] -> die path (n ^ " is priced at no ordering on "
                          ^ (List.nth tgts t).tname)
        | _  -> die path (n ^ " on " ^ (List.nth tgts t).tname
                          ^ " wants one any row or all four bit rows")) tgts)
    fenced

(* Three families of cache bits, one per generation, and a target's accesses
   are priced with one any row or with the whole of one family. *)

let gafam = [ [ "dlc"; "glc"; "glcdlc"; "none" ];
              [ "none"; "sc0"; "sc0sc1"; "sc1" ];
              [ "cu"; "dev"; "se"; "sys" ] ]

let gacheck path tgts accs =
  List.iter (fun k ->
    List.iter (fun a ->
      List.iteri (fun t _ ->
        let l = List.sort compare
            (List.filter_map (fun r ->
              if r.gak = k && r.gaa = a && within tgts t r.gasp
              then Some r.gab else None) accs) in
        if l <> [ "any" ] && not (List.mem l gafam) then
          die path (k ^ " " ^ a ^ " on " ^ (List.nth tgts t).tname
                    ^ " wants one any row or the whole of one bit family"))
        tgts)
      [ "vmem"; "lds" ])
    [ "load"; "store"; "atom" ]


let emit_tarch path archs =
  let out = open_out_bin path in
  Printf.fprintf out
    "/* Generated from spec/ttx/archs.spec by gen/ltgen.ml. Do not edit. */\n/* Yes, all of it. */\n\n";
  output_string out "#ifndef LT_TTX_ARCH_H\n#define LT_TTX_ARCH_H\n\ntypedef enum {\n";
  output_string out "    LT_T_UNK = 0,\n";
  List.iter (fun a ->
    if a.anote = "" then Printf.fprintf out "    %s,\n" (tcname a.aname)
    else Printf.fprintf out "    %-16s /* %s */\n" (tcname a.aname ^ ",") a.anote) archs;
  output_string out "    LT_T_COUNT\n} lt_tarch_t;\n\n#endif\n";
  close_out out

let check_only specs =
  List.iter (fun (arch, _, path, ins) ->
    List.iter (fun i ->
      let elsewhere =
        List.filter (fun (a, _, _, js) ->
          a <> arch && List.exists (fun j -> j.tmn = i.tmn) js) specs in
      match i.tonly, elsewhere with
      | true, (a, _, _, _) :: _ ->
        die path (i.tmn ^ " is marked only on " ^ arch ^ " but " ^ a ^ " has it too")
      | false, [] when List.length specs > 1 ->
        die path (i.tmn ^ " is on " ^ arch ^ " alone and not marked only")
      | _ -> ()) ins) specs

(* ---- Tensix results not ready on the next cycle ---- *)

type tlrow = { lk : string; lmn : string; lmod : int; lhi : int; llo : int;
               lsp : span }

let tlmods path mn ws =
  let rec go acc = function
    | ("in" :: _) as r -> (acc, r)
    | x :: r ->
      (match int_of_string_opt x with
       | Some v when v >= 0 && v < 16 -> go (acc lor (1 lsl v)) r
       | _ -> die path (mn ^ ": " ^ x ^ " is not a modifier from 0 to 15"))
    | [] -> (acc, [])
  in
  match ws with
  | "mod" :: r -> go 0 r
  | r -> (0, r)

let tlnum path mn what top x =
  match int_of_string_opt x with
  | Some v when v >= 0 && v <= top -> v
  | _ -> die path (Printf.sprintf "%s: %s is not a %s from 0 to %d" mn x what top)

let read_ttxlate path =
  let rs = ref [] in
  List.iter (fun w ->
    match w with
    | "isa" :: _ | "format" :: _ -> ()
    | "late" :: mn :: rest ->
      let (m, r) = tlmods path mn rest in
      rs := { lk = "late"; lmn = mn; lmod = m; lhi = 0; llo = 0;
              lsp = span_of path r } :: !rs
    | "stall" :: rest ->
      rs := { lk = "stall"; lmn = ""; lmod = 0; lhi = 0; llo = 0;
              lsp = span_of path rest } :: !rs
    | "blind" :: mn :: h :: l :: rest ->
      let (hi, lo) = (tlnum path mn "bit" 31 h, tlnum path mn "bit" 31 l) in
      if hi < lo then die path (mn ^ " has its bits the wrong way round");
      let (m, r) = match rest with
        | "mod" :: v :: r -> (tlnum path mn "modifier mask" 15 v, r)
        | r -> (0, r) in
      rs := { lk = "blind"; lmn = mn; lmod = m; lhi = hi; llo = lo;
              lsp = span_of path r } :: !rs
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  if not (List.exists (fun r -> r.lk = "late") !rs) then die path "no late lines";
  List.rev !rs

let tlcheck path archs tspecs rows =
  let tg = List.map (fun a -> { tname = a.aname; tnote = "" }) archs in
  List.iter (fun r ->
    if r.lk <> "stall" then
      List.iteri (fun i a ->
        if within tg i r.lsp then
          match List.find_opt (fun (n, _, _, _) -> n = a.aname) tspecs with
          | Some (_, _, _, ins) ->
            if not (List.exists (fun j -> j.tmn = r.lmn) ins) then
              die path (r.lmn ^ " is not an instruction on " ^ a.aname)
          | None -> die path ("no spec for " ^ a.aname)) archs) rows

let emit_ttxlate cpath archs rows =
  let c = open_out_bin cpath in
  let last = match List.rev archs with a :: _ -> a.aname | [] -> "" in
  let lo s = tcname (if s.slo = "" then (List.hd archs).aname else s.slo) in
  let hi s = tcname (if s.shi = "" then last else s.shi) in
  let rows k = List.filter (fun r -> r.lk = k) rows in
  let table ty nm k f =
    Printf.fprintf c "const %s %s[] = {\n" ty nm;
    List.iter (fun r -> output_string c (f r)) (rows k);
    Printf.fprintf c "};\n\nconst uint32_t %sn =\n    (uint32_t)(sizeof %s / sizeof %s[0]);\n\n" nm nm nm in
  output_string c "/* Generated from spec/ttx/late.spec by gen/ltgen.ml. Do not edit. */\n\n";
  output_string c "#include \"lt_ttx.h\"\n\n";
  table "lt_tlate_t" "lt_ttx_late" "late" (fun r ->
    Printf.sprintf "    { %-14s 0x%04Xu, %-16s %s },\n" ("\"" ^ r.lmn ^ "\",")
      r.lmod (lo r.lsp ^ ",") (hi r.lsp));
  table "lt_tspan_t" "lt_ttx_stall" "stall" (fun r ->
    Printf.sprintf "    { %-16s %s },\n" (lo r.lsp ^ ",") (hi r.lsp));
  table "lt_tblind_t" "lt_ttx_blind" "blind" (fun r ->
    Printf.sprintf "    { %-14s %2du, %2du, 0x%Xu, %-16s %s },\n" ("\"" ^ r.lmn ^ "\",")
      r.lhi r.llo r.lmod (lo r.lsp ^ ",") (hi r.lsp));
  close_out c

let lay_ttx archs specs =
  let narch = List.length archs + 1 in
  let idx = Array.make (narch * 256) (-1) in
  let all = ref [] and n = ref 0 in
  List.iter (fun a ->
    let (_, _, path, ins) =
      match List.filter (fun (x, _, _, _) -> x = a.aname) specs with
      | [s] -> s
      | []  -> die "spec/ttx" ("no spec for arch " ^ a.aname)
      | _   -> die "spec/ttx" ("more than one spec for arch " ^ a.aname) in
    let t = match idx_of (List.map (fun a -> { tname = a.aname; tnote = "" }) archs)
                         a.aname with
      | Some k -> k + 1 | None -> die path "unreachable" in
    List.iter (fun i ->
      let slot = t * 256 + i.top in
      if idx.(slot) >= 0 then
        die path (Printf.sprintf "%s and %s both claim op 0x%02X on %s"
                    i.tmn (List.nth (List.rev !all) idx.(slot)).tmn i.top a.aname);
      idx.(slot) <- !n;
      all := i :: !all;
      incr n) ins) archs;
  (idx, List.rev !all)

let emit_ttx path archs specs ids =
  List.iter (fun (a, _, p, _) ->
    if not (List.exists (fun x -> x.aname = a) archs) then
      die p ("unknown arch " ^ a)) specs;
  check_only specs;
  let (idx, all) = lay_ttx archs specs in
  let out = open_out_bin path in
  Printf.fprintf out "/* Generated from %s by gen/ltgen.ml. Do not edit. */\n/* Do not edit means do not edit. */\n\n"
    (String.concat ", " (List.map (fun (_, _, p, _) -> p) specs));
  output_string out "#include \"lt_ttx.h\"\n\n";
  output_string out "const lt_tf_t lt_ttx_fld[] = {\n";
  List.iter (fun i ->
    List.iter (fun f ->
      Printf.fprintf out "    { %-28s %2uu, %2uu },\n"
        ("\"" ^ f.tfn ^ "\",") f.tlo (f.thi - f.tlo + 1)) i.tflds) all;
  output_string out "};\n\n";
  output_string out
    "const uint32_t lt_ttx_fldn =\n    (uint32_t)(sizeof lt_ttx_fld / sizeof lt_ttx_fld[0]);\n\n";
  output_string out "const lt_ti_t lt_ttx_ins[] = {\n";
  let fb = ref 0 in
  List.iter (fun i ->
    let nf = List.length i.tflds in
    Printf.fprintf out "    { 0x%02Xu, %2uu, %4uu, \"%s\" },\n" i.top nf !fb i.tmn;
    fb := !fb + nf) all;
  output_string out "};\n\n";
  output_string out
    "const uint32_t lt_ttx_insn =\n    (uint32_t)(sizeof lt_ttx_ins / sizeof lt_ttx_ins[0]);\n\n";
  output_string out "const int16_t lt_ttx_idx[] = {\n";
  Array.iteri (fun t a ->
    Printf.fprintf out "    /* %s */\n   " (if t = 0 then "LT_T_UNK" else tcname a.aname);
    for o = 0 to 255 do
      Printf.fprintf out " %3d," idx.(t * 256 + o);
      if (o + 1) mod 16 = 0 && o < 255 then output_string out "\n   "
    done;
    output_string out "\n")
    (Array.of_list ({ aname = ""; anote = "" } :: archs));
  output_string out "};\n\n";
  output_string out "const char *const lt_ttx_fnm[] = {\n";
  List.iter (fun n -> Printf.fprintf out "    \"%s\",\n" n) ids;
  output_string out "};\n\n";
  output_string out "const char *const lt_ttx_src[] = {\n    \"\",\n";
  List.iter (fun a ->
    let (_, pv, _, _) = List.find (fun (x, _, _, _) -> x = a.aname) specs in
    Printf.fprintf out "    \"%s\",\n" pv) archs;
  output_string out "};\n";
  close_out out;
  List.length all
(* ---- Tensix state ---- *)

type tst = { sn : string; sbk : string; sar : string; si : int; ssh : int; sm : int }
type tdf = { dar : string; dm0 : int; dnm : string;
             dlb : int; dlc : string; dsb : int; dsc : string }

let read_state path =
  let pv = ref "" and st = ref [] and df = ref [] in
  let num s = try int_of_string s with _ -> die path ("not a number: " ^ s) in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "format" :: _ -> ()
    | "state" :: n :: b :: a :: i :: sh :: m :: _ ->
      if b <> "thd" && b <> "cfg" && b <> "rwc" && b <> "lan" && b <> "syn" then
        die path (n ^ " names bank " ^ b ^ ", not thd, cfg, rwc, lan or syn");
      st := { sn = n; sbk = b; sar = a; si = num i; ssh = num sh; sm = num m } :: !st
    | "dfmt" :: a :: m0 :: n :: lb :: lc :: sb :: sc :: _ ->
      df := { dar = a; dm0 = num m0; dnm = n; dlb = num lb; dlc = lc;
              dsb = num sb; dsc = sc } :: !df
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  if !pv = "" then die path "no source line; every format states where it came from";
  (!pv, List.rev !st, List.rev !df)

let scname n = "LT_TS_" ^ String.uppercase_ascii n
let dcname n = "LT_TD_" ^ String.uppercase_ascii n

let uniq l =
  let acc = ref [] in
  List.iter (fun x -> if not (List.mem x !acc) then acc := x :: !acc) l;
  List.rev !acc

let emit_state hpath cpath archs pv st df =
  let names = uniq (List.map (fun s -> s.sn) st) in
  let convs = uniq (List.map (fun d -> d.dlc) df @ List.map (fun d -> d.dsc) df) in
  let arow  = { aname = ""; anote = "" } :: archs in
  List.iter (fun s ->
    if not (List.exists (fun a -> a.aname = s.sar) archs) then
      die "spec/ttx/state.spec" (s.sn ^ " names unknown arch " ^ s.sar)) st;
  List.iter (fun d ->
    if not (List.exists (fun a -> a.aname = d.dar) archs) then
      die "spec/ttx/state.spec" (d.dnm ^ " names unknown arch " ^ d.dar);
    if d.dm0 < 0 || d.dm0 > 15 then
      die "spec/ttx/state.spec" (d.dnm ^ " sits outside instr_mod0 0..15")) df;
  List.iter (fun a ->
    for m = 0 to 15 do
      if List.length (List.filter (fun d -> d.dar = a.aname && d.dm0 = m) df) <> 1 then
        die "spec/ttx/state.spec"
          (Printf.sprintf "%s needs exactly one dfmt for instr_mod0 %d" a.aname m)
    done;
    List.iter (fun n ->
      if List.length (List.filter (fun s -> s.sar = a.aname && s.sn = n) st) > 1 then
        die "spec/ttx/state.spec" (n ^ " is claimed twice on " ^ a.aname)) names) archs;
  let out = open_out_bin hpath in
  Printf.fprintf out
    "/* Generated from spec/ttx/state.spec by gen/ltgen.ml. Do not edit. */\n/* State the hardware keeps, not state we invented. */\n\n";
  output_string out "#ifndef LT_TTX_STATE_H\n#define LT_TTX_STATE_H\n\ntypedef enum {\n";
  List.iter (fun n -> Printf.fprintf out "    %s,\n" (scname n)) names;
  output_string out "    LT_TS_COUNT\n} lt_tsid_t;\n\ntypedef enum {\n";
  output_string out "    LT_TB_THD = 0,\n    LT_TB_CFG,\n    LT_TB_RWC,\n    LT_TB_LAN,\n    LT_TB_SYN,\n    LT_TB_NONE\n} lt_tbank_t;\n\ntypedef enum {\n";
  List.iter (fun c -> Printf.fprintf out "    %s,\n" (dcname c)) convs;
  output_string out "    LT_TD_COUNT\n} lt_tconv_t;\n\n#endif\n";
  close_out out;
  let out = open_out_bin cpath in
  Printf.fprintf out
    "/* Generated from spec/ttx/state.spec by gen/ltgen.ml. Do not edit. */\n/* The numbers came out of cfg_defines.h, not out of anyone's head. */\n\n";
  output_string out "#include \"lt_ttx.h\"\n\n";
  Printf.fprintf out "const char *const lt_ttx_stsrc = \"%s\";\n\n" pv;
  output_string out "const char *const lt_ttx_stnm[] = {\n";
  List.iter (fun n -> Printf.fprintf out "    \"%s\",\n" n) names;
  output_string out "};\n\n";
  output_string out "const char *const lt_ttx_cvnm[] = {\n";
  List.iter (fun c -> Printf.fprintf out "    \"%s\",\n" c) convs;
  output_string out "};\n\n";
  output_string out "const lt_tst_t lt_ttx_st[][LT_TS_COUNT] = {\n";
  List.iter (fun a ->
    Printf.fprintf out "    { /* %s */\n" (if a.aname = "" then "LT_T_UNK" else tcname a.aname);
    List.iter (fun n ->
      match List.find_opt (fun s -> s.sar = a.aname && s.sn = n) st with
      | None   -> Printf.fprintf out "        { LT_TB_NONE, %5d, %2uu, 0x%08Xu },\n" (-1) 0 0
      | Some s ->
        Printf.fprintf out "        { LT_TB_%s, %5d, %2uu, 0x%08Xu },\n"
          (String.uppercase_ascii s.sbk) s.si s.ssh s.sm) names;
    output_string out "    },\n") arow;
  output_string out "};\n\n";
  output_string out "const lt_tdf_t lt_ttx_dfmt[][16] = {\n";
  List.iter (fun a ->
    Printf.fprintf out "    { /* %s */\n" (if a.aname = "" then "LT_T_UNK" else tcname a.aname);
    for m = 0 to 15 do
      match List.find_opt (fun d -> d.dar = a.aname && d.dm0 = m) df with
      | None   -> Printf.fprintf out "        { 0u, 0u, %s, %s },\n"
                    (dcname (List.hd convs)) (dcname (List.hd convs))
      | Some d -> Printf.fprintf out "        { %2uu, %2uu, %-16s %-16s /* %s */\n"
                    d.dlb d.dsb (dcname d.dlc ^ ",") (dcname d.dsc ^ " },") d.dnm
    done;
    output_string out "    },\n") arow;
  output_string out "};\n";
  close_out out;
  (List.length names, List.length convs)

(* ---- SASS ---- *)

type sfld = { fnm : string; fhi : int; flo : int; fsrc : string }
type sslot = { sname : string; sbits : (string * (int * int)) list }
type sform = { fno : int; bkind : string; bsrc : int; csrc : int }

type sins = {
  smn    : string;
  sop    : int;
  sfix   : bool;
  sforms : int;
  ssrcs  : int;
  smods  : int;
  slo    : string;
  shi    : string;
  sflags : string list;
  srel   : string;
  sflds  : sfld list;
}

type sval = {
  vfld   : string;
  vmn    : string;
  vkind  : string;
  vnames : (int * string) list;
}

type ssent = { skd : string; sval : int; snm : string }

type sspec = {
  sprov  : string;
  sophi  : int;
  soplo  : int;
  sfmhi  : int;
  sfmlo  : int;
  scomm  : sfld list;
  sslots : sslot list;
  sfrms  : sform list;
  sinsns : sins list;
  svals  : sval list;
  ssnts  : ssent list;
}

let sflag_of path = function
  | "branch" -> "LT_SF_BRANCH"
  | "exit"   -> "LT_SF_EXIT"
  | "wait"   -> "LT_SF_WAIT"
  | f        -> die path ("unknown sass flag " ^ f)

let skind_of path = function
  | "reg"  -> "LT_SK_REG"
  | "imm"  -> "LT_SK_IMM"
  | "cb"   -> "LT_SK_CB"
  | "ureg" -> "LT_SK_UREG"
  | k      -> die path ("unknown source kind " ^ k)

let sbits path s =
  match String.index_opt s ':' with
  | Some _ -> bits path s
  | None   -> let b = int_of_string s in (b, b)

let split1 path c tok =
  match String.index_opt tok c with
  | None   -> die path ("expected " ^ String.make 1 c ^ " in " ^ tok)
  | Some i -> (String.sub tok 0 i, String.sub tok (i + 1) (String.length tok - i - 1))

let kv path tok =
  let (n, v) = split1 path '=' tok in (n, sbits path v)

let src_no path s =
  if String.length s = 4 && String.sub s 0 3 = "src" && s.[3] >= '0' && s.[3] <= '2'
  then Char.code s.[3] - Char.code '0'
  else die path ("bad source name " ^ s)

let smask_of path s =
  match String.index_opt s '.' with
  | Some _ ->
    let (a, b) = range path s in
    let a = int_of_string a and b = int_of_string b in
    let m = ref 0 in
    for i = a to b do m := !m lor (1 lsl i) done; !m
  | None ->
    List.fold_left (fun m t -> m lor (1 lsl int_of_string t)) 0
      (String.split_on_char ',' s)

let sform_of path n b c =
  let (bk, bv) = split1 path '=' b in
  let (ck, cv) = split1 path '=' c in
  if bk <> "b" || ck <> "c" then die path ("form " ^ n ^ " must give b= and c=");
  let (bs, kind) = split1 path ':' bv in
  { fno = int_of_string n; bkind = skind_of path kind;
    bsrc = src_no path bs; csrc = src_no path cv }

let read_sins path name rest =
  let op = ref (-1) and fix = ref false and forms = ref (-1) and srcs = ref 0 in
  let mods = ref 0 and lo = ref "" and hi = ref "" and fl = ref [] in
  let rel = ref "" and flds = ref [] in
  let rec scan = function
    | [] -> ()
    | a :: r when String.length a > 3 && String.sub a 0 3 = "op=" ->
      op := int_of_string (String.sub a 3 (String.length a - 3)); scan r
    | "fixed" :: r -> fix := true; forms := 0; scan r
    | "alu" :: fs :: r -> forms := smask_of path fs; scan r
    | "srcs" :: s :: r -> srcs := smask_of path s; scan r
    | "mods" :: r -> mods := 1; scan r
    | "mods16" :: r -> mods := 2; scan r
    | "negb" :: r -> mods := 3; scan r
    | "in" :: rng :: r -> let (l, h) = range path rng in lo := l; hi := h; scan r
    | "rel" :: f :: r -> rel := f; fl := "LT_SF_REL" :: !fl; scan r
    | "is" :: r ->
      let rec take = function
        | [] -> []
        | ("rel" :: _) as t -> t
        | (f :: _) as t when String.contains f '=' -> t
        | f :: t -> fl := sflag_of path f :: !fl; take t
      in scan (take r)
    | a :: r when String.contains a '=' ->
      let (n, (h, l)) = kv path a in
      flds := { fnm = n; fhi = h; flo = l; fsrc = "" } :: !flds; scan r
    | a :: _ -> die path ("unexpected token " ^ a)
  in
  scan rest;
  if !op < 0 then die path (name ^ " has no op=");
  if !forms < 0 then die path (name ^ " is neither alu nor fixed");
  if !lo = "" then die path (name ^ " has no in-range");
  if !fix && !srcs <> 0 then die path (name ^ " is fixed but names sources");
  if (not !fix) && (!forms land 1) <> 0 then die path (name ^ " claims form 0");
  if (not !fix) && !forms = 0 then die path (name ^ " admits no form");
  if !rel <> "" && not (List.exists (fun f -> f.fnm = !rel) !flds) then
    die path (name ^ " rel names a field it does not have");
  { smn = name; sop = !op; sfix = !fix; sforms = !forms; ssrcs = !srcs;
    smods = !mods; slo = !lo; shi = !hi; sflags = List.rev !fl; srel = !rel;
    sflds = List.rev !flds }

let skinds = [ "reg"; "ureg"; "pred"; "upred"; "numeric"; "unnamed" ]

let read_vals path spec rest =
  let (mn, fld) = match String.index_opt spec '.' with
    | None   -> ("", spec)
    | Some i -> (String.sub spec 0 i,
                 String.sub spec (i + 1) (String.length spec - i - 1)) in
  match rest with
  | [ k ] when List.mem k skinds ->
    { vfld = fld; vmn = mn; vkind = k; vnames = [] }
  | [] -> die path ("vals " ^ spec ^ " says nothing")
  | _ ->
    let one t =
      let (v, nm) = split1 path '=' t in
      match int_of_string_opt v with
      | Some n when n >= 0 && n < 256 -> (n, nm)
      | _ -> die path ("vals " ^ spec ^ " value " ^ v ^ " is not 0..255") in
    let ns = List.map one rest in
    List.iter (fun (a, _) ->
      if List.length (List.filter (fun (b, _) -> a = b) ns) > 1 then
        die path (Printf.sprintf "vals %s names %d twice" spec a)) ns;
    { vfld = fld; vmn = mn; vkind = "named"; vnames = ns }

let read_sass path =
  let pv = ref "" and ophi = ref (-1) and oplo = ref (-1) in
  let fmhi = ref (-1) and fmlo = ref (-1) in
  let comm = ref [] and slots = ref [] and forms = ref [] and acc = ref [] in
  let vls = ref [] and snt = ref [] in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "width" :: _ | "format" :: _ -> ()
    | "vals" :: spec :: rest -> vls := read_vals path spec rest :: !vls
    | "sentinel" :: k :: v :: nm :: _ ->
      if not (List.mem k skinds) then die path ("sentinel " ^ k ^ " is not a kind");
      snt := { skd = k; sval = int_of_string v; snm = nm } :: !snt
    | "field" :: "op" :: r :: _ -> let (h, l) = bits path r in ophi := h; oplo := l
    | "field" :: "form" :: r :: _ -> let (h, l) = bits path r in fmhi := h; fmlo := l
    | "field" :: n :: r :: _ ->
      let (h, l) = sbits path r in
      comm := { fnm = n; fhi = h; flo = l; fsrc = "" } :: !comm
    | "slot" :: n :: rest -> slots := { sname = n; sbits = List.map (kv path) rest } :: !slots
    | "form" :: n :: b :: c :: _ -> forms := sform_of path n b c :: !forms
    | "insn" :: name :: rest -> acc := read_sins path name rest :: !acc
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  if !pv = "" then die path "no source line; every format states where it came from";
  if String.length !pv < 10 || String.sub !pv 0 9 <> "nak-mesa-" then
    die path "source must name the Mesa commit as nak-mesa-<hash>";
  if !ophi < 0 then die path "no field op";
  if !fmhi < 0 then die path "no field form";
  if !fmlo <> !ophi + 1 then die path "form must sit directly above op";
  List.iter (fun s ->
    if not (List.mem s.sname [ "a"; "b"; "c"; "ha"; "hb"; "hc" ]) then
      die path ("unknown slot " ^ s.sname)) !slots;
  List.iter (fun n ->
    if not (List.exists (fun s -> s.sname = n) !slots) then die path ("no slot " ^ n))
    [ "a"; "b"; "c"; "ha"; "hb"; "hc" ];
  List.iter (fun f ->
    if f.fno < 1 || f.fno > 7 then die path "forms run 1..7";
    if List.length (List.filter (fun g -> g.fno = f.fno) !forms) > 1 then
      die path (Printf.sprintf "form %d given twice" f.fno)) !forms;
  { sprov = !pv; sophi = !ophi; soplo = !oplo; sfmhi = !fmhi; sfmlo = !fmlo;
    scomm = List.rev !comm; sslots = List.rev !slots; sfrms = List.rev !forms;
    sinsns = List.rev !acc; svals = List.rev !vls; ssnts = List.rev !snt }

let overlap a b = a.flo <= b.fhi && b.flo <= a.fhi

let check_sins path sp names =
  let nfix = 1 lsl (sp.sfmhi - sp.soplo + 1) in
  let nalu = 1 lsl (sp.sophi - sp.soplo + 1) in
  let slot n = List.find (fun s -> s.sname = n) sp.sslots in
  let modbit n key =
    match List.assoc_opt key (slot n).sbits with
    | Some (h, l) -> Some { fnm = n ^ "." ^ key; fhi = h; flo = l; fsrc = "" }
    | None -> None in
  List.iter (fun i ->
    let all = sp.scomm @ i.sflds in
    List.iter (fun f ->
      if f.fhi > 127 || f.flo > f.fhi then
        die path (Printf.sprintf "%s field %s is malformed" i.smn f.fnm);
      if not (List.mem f.fnm names) then die path ("unknown field " ^ f.fnm)) all;
    let rec pairs = function
      | [] -> ()
      | f :: r ->
        List.iter (fun g ->
          if overlap f g then
            die path (Printf.sprintf "%s fields %s and %s overlap" i.smn f.fnm g.fnm)) r;
        pairs r
    in
    pairs all;
    if i.sfix && i.sop >= nfix then
      die path (Printf.sprintf "%s op 0x%X exceeds the opcode field" i.smn i.sop);
    if (not i.sfix) && i.sop >= nalu then
      die path (Printf.sprintf "%s op 0x%X exceeds the alu op field" i.smn i.sop);
    if i.smods <> 0 then
      for f = 1 to 7 do
        if (i.sforms lsr f) land 1 = 1 then begin
          let fm = match List.find_opt (fun x -> x.fno = f) sp.sfrms with
            | Some x -> x
            | None -> die path (Printf.sprintf "%s uses undefined form %d" i.smn f) in
          let pre = if i.smods = 2 then "h" else "" in
          let one = i.smods = 3 in
          let live = (if i.ssrcs land 1 <> 0 && not one then [ pre ^ "a" ] else [])
                   @ (if (i.ssrcs lsr fm.bsrc) land 1 <> 0 then [ pre ^ "b" ] else [])
                   @ (if (i.ssrcs lsr fm.csrc) land 1 <> 0 && not one then [ pre ^ "c" ] else []) in
          List.iter (fun n ->
            List.iter (fun key ->
              match modbit n key with
              | None -> ()
              | Some m ->
                List.iter (fun g ->
                  if overlap m g then
                    die path (Printf.sprintf "%s field %s overlaps the %s modifier"
                                i.smn g.fnm m.fnm)) all)
              (if i.smods = 3 then [ "neg" ] else [ "neg"; "abs"; "swz" ])) live
        end
      done) sp.sinsns

let sname_of t = "LT_S_" ^ String.uppercase_ascii t
let sfid_of n = "LT_SN_" ^ String.uppercase_ascii n

let emit_sslot c path sp =
  output_string c "const lt_sslot_t lt_sslot[2][3] = {\n";
  List.iter (fun row ->
  output_string c "  {\n";
  List.iter (fun n ->
    let s = List.find (fun s -> s.sname = n) sp.sslots in
    let parts = [ ("reg", "LT_SS_REG"); ("imm", "LT_SS_IMM"); ("cbo", "LT_SS_CBO");
                  ("cbi", "LT_SS_CBI"); ("ur", "LT_SS_UR"); ("swz", "LT_SS_SWZ");
                  ("neg", "LT_SS_NEG"); ("abs", "LT_SS_ABS"); ("cx", "LT_SS_CX") ] in
    List.iter (fun (key, _) ->
      if not (List.mem_assoc key parts) then
        die path ("slot " ^ n ^ " has unknown part " ^ key)) s.sbits;
    let rng key = match List.assoc_opt key s.sbits with
      | Some (hi, lo) -> Printf.sprintf "{ %3uu, %3uu }" hi lo
      | None -> "{   0u,   0u }" in
    let bit key = match List.assoc_opt key s.sbits with
      | Some (hi, lo) ->
        if hi <> lo then die path ("slot " ^ n ^ " " ^ key ^ " is one bit");
        Printf.sprintf "%3uu" hi
      | None -> "  0u" in
    let has = List.filter_map (fun (key, flag) ->
        if List.mem_assoc key s.sbits then Some flag else None) parts in
    Printf.fprintf c "    { %s, %s, %s, %s, %s, %s, %s, %s, %s,\n      %s },\n"
      (rng "reg") (rng "imm") (rng "cbo") (rng "cbi") (rng "ur") (rng "swz")
      (bit "neg") (bit "abs") (bit "cx")
      (match has with [] -> "0u" | l -> String.concat " | " l)) row;
  output_string c "  },\n") [ [ "a"; "b"; "c" ]; [ "ha"; "hb"; "hc" ] ];
  output_string c "};\n\n";
  output_string c "const lt_sform_t lt_sform[8] = {\n";
  for f = 0 to 7 do
    match List.find_opt (fun x -> x.fno = f) sp.sfrms with
    | Some x -> Printf.fprintf c "    { %-12s %uu, %uu },\n" (x.bkind ^ ",") x.bsrc x.csrc
    | None   -> output_string c "    { LT_SK_NONE,  0u, 0u },\n"
  done;
  output_string c "};\n\n"

let claim_sass path tgts sp =
  let ntgt = List.length tgts + 1 in
  let last = match List.rev tgts with t :: _ -> t.tname | [] -> "" in
  let nop  = 1 lsl (sp.sfmhi - sp.soplo + 1) in
  let tbl  = Array.make (ntgt * nop) (-1) in
  let fsh  = sp.sfmlo - sp.soplo in
  let claim k i op12 =
    let hi = if i.shi = "" then last else i.shi in
    let a = match idx_of tgts i.slo with Some a -> a + 1
            | None -> die path ("unknown target " ^ i.slo) in
    let b = match idx_of tgts hi with Some b -> b + 1
            | None -> die path ("unknown target " ^ hi) in
    if b < a then die path (i.smn ^ " has an inverted range");
    for t = a to b do
      let s = t * nop + op12 in
      if tbl.(s) >= 0 then
        die path (Printf.sprintf "%s and %s both claim opcode 0x%03X on %s"
                    i.smn (List.nth sp.sinsns tbl.(s)).smn op12
                    (List.nth tgts (t - 1)).tname);
      tbl.(s) <- k
    done in
  List.iteri (fun k i ->
    if i.sfix then claim k i i.sop
    else for f = 1 to 7 do
      if (i.sforms lsr f) land 1 = 1 then claim k i (i.sop lor (f lsl fsh))
    done) sp.sinsns

let emit_ssrg path prov pairs =
  let out = open_out_bin path in
  Printf.fprintf out "/* Generated from %s by gen/ltgen.ml. Do not edit. */
/* Touch it and the generator wins anyway. */

" path;
  output_string out "#include \"lt_sass.h\"

";
  output_string out "const lt_ssr_t lt_sass_sreg[] = {
";
  List.iter (fun (g, r) ->
    let n = try int_of_string g with _ -> die path ("s2r index " ^ g ^ " is not a number") in
    if n < 0 || n > 255 then die path ("s2r index " ^ g ^ " lies outside 0..255");
    Printf.fprintf out "    { %3uu, %s },
" n (isrname r)) pairs;
  output_string out "};

";
  output_string out "const uint32_t lt_sass_sregn =
    (uint32_t)(sizeof lt_sass_sreg / sizeof lt_sass_sreg[0]);

";
  Printf.fprintf out "const char *const lt_sass_srsrc = \"%s\";
" prov;
  close_out out

let read_probed path =
  let pv = ref "" and acc = ref [] and vls = ref [] and add = ref [] in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "format" :: _ -> ()
    | "vals" :: spec :: rest -> vls := read_vals path spec rest :: !vls
    | "insn" :: name :: rest -> acc := read_sins path name rest :: !acc
    | "fields" :: name :: rest ->
      let op = ref (-1) and lo = ref "" and hi = ref "" and fs = ref [] in
      let rec scan = function
        | [] -> ()
        | a :: r when String.length a > 3 && String.sub a 0 3 = "op=" ->
          op := int_of_string (String.sub a 3 (String.length a - 3)); scan r
        | "in" :: rng :: r ->
          let (l, h) = range path rng in lo := l; hi := h; scan r
        | a :: r when String.contains a '=' ->
          let (n, (h, l)) = kv path a in
          fs := { fnm = n; fhi = h; flo = l; fsrc = "" } :: !fs; scan r
        | a :: _ -> die path ("fields " ^ name ^ " takes name=bits, not " ^ a) in
      scan rest;
      if !fs = [] then die path ("fields " ^ name ^ " names no field");
      add := (name, !op, !lo, !hi, List.rev !fs) :: !add
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  if !pv = "" then die path "no source line; every format states where it came from";
  if String.length !pv < 15 || String.sub !pv 0 14 <> "probed-driver-" then
    die path "source must name the probe as probed-driver-<target>";
  let stamp f = { f with fsrc = !pv } in
  let acc = List.rev_map (fun i -> { i with sflds = List.map stamp i.sflds }) !acc in
  let add = List.rev_map (fun (m, o, l, h, fs) -> (m, o, l, h, List.map stamp fs)) !add in
  (!pv, List.rev acc, List.rev !vls, List.rev add)

let sblame own f = if f.fsrc = "" then own else f.fsrc

let shits (m, o, l, h, _) i =
  i.smn = m && (o < 0 || o = i.sop) && (l = "" || (l = i.slo && h = i.shi))

let sfrow m o l h =
  m ^ (if o < 0 then "" else Printf.sprintf " op=0x%03X" o)
    ^ (if l = "" then "" else " in " ^ l ^ ".." ^ h)

let sfmerge path own prov ins pins rows =
  List.iter (fun ((m, o, l, h, _) as w) ->
    if List.length (List.filter (fun (n, p, a, b, _) ->
        n = m && p = o && a = l && b = h) rows) > 1 then
      die path ("fields " ^ sfrow m o l h ^ " given twice");
    if List.exists (shits w) pins then
      die path ("fields " ^ sfrow m o l h ^ " adds to an entry this file defines");
    if not (List.exists (shits w) ins) then
      die path ("fields " ^ sfrow m o l h ^ " names no entry any other file defines"))
    rows;
  List.map (fun i ->
    match List.filter (fun w -> shits w i) rows with
    | [] -> i
    | ws ->
      let fs = List.concat_map (fun (_, _, _, _, f) -> f) ws in
      let clash f g =
        if overlap f g then
          die path (Printf.sprintf
            "%s field %s from %s and field %s from %s both claim bits %d:%d"
            i.smn f.fnm (sblame prov f) g.fnm (sblame own g)
            (min f.fhi g.fhi) (max f.flo g.flo)) in
      let rec pairs = function
        | [] -> ()
        | f :: r -> List.iter (clash f) r; pairs r in
      List.iter (fun f -> List.iter (clash f) i.sflds) fs;
      pairs fs;
      { i with sflds = i.sflds @ fs }) ins

let svk_of = function
  | "reg"     -> "LT_SV_REG"
  | "ureg"    -> "LT_SV_UREG"
  | "pred"    -> "LT_SV_PRED"
  | "upred"   -> "LT_SV_UPRED"
  | "numeric" -> "LT_SV_NUM"
  | "unnamed" -> "LT_SV_UNNAMED"
  | _         -> "LT_SV_NAMED"

let check_svals path sp names =
  let wide f =
    List.exists (fun g -> g.fnm = f && g.fhi > g.flo)
      (sp.scomm @ List.concat_map (fun i -> i.sflds) sp.sinsns) in
  List.iter (fun v ->
    if not (List.mem v.vfld names) then
      die path ("vals names " ^ v.vfld ^ ", which no instruction has");
    if v.vmn <> "" then begin
      let hits = List.filter (fun i -> i.smn = v.vmn) sp.sinsns in
      if hits = [] then die path ("vals " ^ v.vmn ^ "." ^ v.vfld ^ " names no instruction");
      if not (List.exists (fun i -> List.exists (fun f -> f.fnm = v.vfld) i.sflds) hits)
      then die path ("vals " ^ v.vmn ^ "." ^ v.vfld ^ ": that instruction has no such field")
    end) sp.svals;
  List.iter (fun v ->
    if List.length (List.filter (fun w -> w.vfld = v.vfld && w.vmn = v.vmn) sp.svals) > 1
    then die path ("vals " ^ v.vfld ^ " given twice")) sp.svals;
  List.iter (fun f ->
    if wide f && not (List.exists (fun v -> v.vmn = "" && v.vfld = f) sp.svals) then
      die path (f ^ " is wider than one bit and no vals line says what its values are called"))
    names

let emit_sval path sp names =
  let out = open_out_bin path in
  Printf.fprintf out "/* Generated from spec/sass/sm70.spec by gen/ltgen.ml. Do not edit. */
/* The words a field's bits go by, where anything on disk says. */

";
  output_string out "#include \"lt_sass.h\"

";
  let kinds = [ ("LT_SV_NONE", ""); ("LT_SV_NUM", "numeric");
                ("LT_SV_UNNAMED", "unnamed"); ("LT_SV_REG", "reg");
                ("LT_SV_UREG", "ureg"); ("LT_SV_PRED", "pred");
                ("LT_SV_UPRED", "upred"); ("LT_SV_NAMED", "") ] in
  let snt k = List.find_opt (fun t -> t.skd = k) sp.ssnts in
  List.iter (fun t ->
    if not (List.exists (fun (_, k) -> k = t.skd && k <> "") kinds) then
      die "spec/sass/sm70.spec" ("sentinel " ^ t.skd ^ " names no kind"))
    sp.ssnts;
  output_string out "const uint8_t lt_svsnt[LT_SV_COUNT] = {
";
  List.iter (fun (_, k) ->
    match snt k with
    | Some t -> Printf.fprintf out "    %3uu,
" t.sval
    | None   -> output_string out "      0u,
") kinds;
  output_string out "};

";
  output_string out "const char *const lt_svsnm[LT_SV_COUNT] = {
";
  List.iter (fun (_, k) ->
    match snt k with
    | Some t -> Printf.fprintf out "    \"%s\",
" t.snm
    | None   -> output_string out "    NULL,
") kinds;
  output_string out "};

";
  output_string out "const uint8_t lt_svknd[] = {
";
  List.iter (fun f ->
    let k = match List.find_opt (fun v -> v.vmn = "" && v.vfld = f) sp.svals with
      | Some v -> svk_of v.vkind
      | None   -> "LT_SV_NONE" in
    Printf.fprintf out "    %-14s /* %s */
" (k ^ ",") f) names;
  output_string out "};

";
  let rows = List.concat_map (fun v ->
      List.map (fun (n, nm) -> (v.vfld, v.vmn, n, nm)) v.vnames) sp.svals in
  let rows = List.sort compare rows in
  output_string out "const lt_sval_t lt_svtb[] = {
";
  List.iter (fun (f, mn, n, nm) ->
    Printf.fprintf out "    { %-14s %3uu, %-9s \"%s\" },
" (sfid_of f ^ ",") n
      ((if mn = "" then "NULL" else "\"" ^ mn ^ "\"") ^ ",") nm) rows;
  output_string out "};

";
  output_string out "const uint32_t lt_svtbn =
    (uint32_t)(sizeof lt_svtb / sizeof lt_svtb[0]);
";
  close_out out;
  List.length rows

let emit_sass cpath hpath tgts sp pprov pins =
  let path = "spec/sass/sm70.spec" in
  let last = match List.rev tgts with t :: _ -> t.tname | [] -> "" in
  let names =
    List.sort_uniq compare
      (List.concat_map (fun i -> List.map (fun f -> f.fnm) i.sflds) sp.sinsns
       @ List.map (fun f -> f.fnm) sp.scomm) in
  check_sins path sp names;
  claim_sass path tgts sp;
  check_svals path sp names;
  let nval = emit_sval "tables/sass_val.c" sp names in

  let h = open_out_bin hpath in
  output_string h "/* Generated from spec/sass/sm70.spec by gen/ltgen.ml. Do not edit. */\n/* Edits here are performance art. */\n\n";
  output_string h "#ifndef LT_SASS_FLD_H\n#define LT_SASS_FLD_H\n\ntypedef enum {\n";
  List.iter (fun n -> Printf.fprintf h "    %s,\n" (sfid_of n)) names;
  output_string h "    LT_SN_COUNT\n} lt_sfid_t;\n\n#endif\n";
  close_out h;

  let c = open_out_bin cpath in
  Printf.fprintf c "/* Generated from %s by gen/ltgen.ml. Do not edit. */\n/* This one as well, before you ask. */\n\n" path;
  output_string c "#include \"lt_sass.h\"\n\n";
  emit_sslot c path sp;

  let srcs = sp.sprov :: List.sort_uniq compare
      (List.filter (fun v -> v <> sp.sprov)
         (List.filter_map (fun f -> if f.fsrc = "" then None else Some f.fsrc)
            (sp.scomm @ List.concat_map (fun i -> i.sflds) sp.sinsns))) in
  let sidx f =
    let rec look k = function
      | [] -> die path ("no source for field " ^ f.fnm)
      | v :: r -> if v = sblame sp.sprov f then k else look (k + 1) r in
    look 0 srcs in

  let nf = ref 0 in
  output_string c "const lt_sfld_t lt_sfld[] = {\n";
  let laid = List.map (fun i ->
    let base = !nf in
    let all = sp.scomm @ i.sflds in
    Printf.fprintf c "    /* %s 0x%03X */\n" i.smn i.sop;
    List.iter (fun f ->
      Printf.fprintf c "    { %-14s %3uu, %3uu, %uu },\n" (sfid_of f.fnm ^ ",")
        f.fhi f.flo (sidx f);
      incr nf) all;
    let rel = if i.srel = "" then -1 else begin
      let rec find k = function
        | [] -> die path (i.smn ^ " rel field missing")
        | f :: r -> if f.fnm = i.srel then k else find (k + 1) r in
      base + find 0 all end in
    (i, base, List.length all, rel)) sp.sinsns in
  output_string c "};\n\n";
  output_string c "const uint32_t lt_sfldn =\n    (uint32_t)(sizeof lt_sfld / sizeof lt_sfld[0]);\n\n";

  output_string c "const lt_si_t lt_sins[] = {\n";
  List.iter (fun (i, base, cnt, rel) ->
    let hi = if i.shi = "" then last else i.shi in
    let fl = match i.sflags with [] -> "0u" | l -> String.concat " | " l in
    Printf.fprintf c "    { 0x%03Xu, %uu, 0x%02Xu, 0x%Xu, %uu, %-11s %-11s %-35s %4uu, %2uu, %4d, \"%s\" },\n"
      i.sop (if i.sfix then 1 else 0) i.sforms i.ssrcs i.smods
      (sname_of i.slo ^ ",") (sname_of hi ^ ",") (fl ^ ",") base cnt rel i.smn) laid;
  output_string c "};\n\n";
  output_string c "const uint32_t lt_sinsn =\n    (uint32_t)(sizeof lt_sins / sizeof lt_sins[0]);\n\n";

  let fmask = (1 lsl (sp.sfmhi - sp.soplo + 1)) - 1 in
  let amask = (1 lsl (sp.sophi - sp.soplo + 1)) - 1 in
  let mats = List.mapi (fun k i ->
    if i.sfix then (fmask, i.sop, k) else (amask, i.sop, k)) sp.sinsns in
  let mats = List.stable_sort
      (fun (a, _, _) (b, _, _) -> compare (popcount b) (popcount a)) mats in
  output_string c "const lt_smat_t lt_smat[] = {\n";
  List.iter (fun (m, s, k) ->
    Printf.fprintf c "    { 0x%03Xu, 0x%03Xu, %3uu },\n" m s k) mats;
  output_string c "};\n\n";
  output_string c "const uint32_t lt_smatn =\n    (uint32_t)(sizeof lt_smat / sizeof lt_smat[0]);\n\n";

  let cf = List.map (fun f -> f.fnm) sp.scomm in
  List.iter (fun n ->
    if not (List.mem n cf) then die path ("a format with no field " ^ n))
    [ "pred"; "pnot" ];
  Printf.fprintf c "const uint32_t lt_scomn = %uu;\n\n" (List.length cf);
  Printf.fprintf c "const uint8_t lt_sprdf = %s;\n" (sfid_of "pred");
  Printf.fprintf c "const uint8_t lt_snotf = %s;\n\n" (sfid_of "pnot");
  output_string c "const uint8_t lt_sctlf[] = {\n";
  List.iter (fun n ->
    if n <> "pred" && n <> "pnot" then
      Printf.fprintf c "    %s,\n" (sfid_of n)) cf;
  output_string c "};\n\n";
  output_string c "const uint32_t lt_sctln =\n    (uint32_t)(sizeof lt_sctlf / sizeof lt_sctlf[0]);\n\n";

  output_string c "const char *const lt_sfnm[] = {\n";
  List.iter (fun n -> Printf.fprintf c "    \"%s\",\n" n) names;
  output_string c "};\n\n";
  Printf.fprintf c "const char *const lt_sprov = \"%s\";\n" sp.sprov;
  Printf.fprintf c "const char *const lt_sprov2 = \"%s\";\n\n" pprov;
  output_string c "const char *const lt_sfsrc[] = {\n";
  List.iter (fun v -> Printf.fprintf c "    \"%s\",\n" v) srcs;
  output_string c "};\n\nconst uint32_t lt_sfsrcn =\n    (uint32_t)(sizeof lt_sfsrc / sizeof lt_sfsrc[0]);\n\n";
  output_string c "const char *const lt_sprobed[] = {\n";
  List.iter (fun i -> Printf.fprintf c "    \"%s\",\n" i.smn) pins;
  output_string c "};\n\nconst uint32_t lt_sprobedn =\n    (uint32_t)(sizeof lt_sprobed / sizeof lt_sprobed[0]);\n\n";
  let smnum n =
    let b = Buffer.create 4 in
    String.iter (fun ch -> if ch >= '0' && ch <= '9' then Buffer.add_char b ch) n;
    if Buffer.length b = 0 then die path ("target " ^ n ^ " states no sm number");
    int_of_string (Buffer.contents b) in
  output_string c "const uint32_t lt_stgtsm[] = {\n";
  List.iter (fun t -> Printf.fprintf c "    %uu,\n" (smnum t.tname)) tgts;
  output_string c "};\n\nconst uint32_t lt_stgtn =\n    (uint32_t)(sizeof lt_stgtsm / sizeof lt_stgtsm[0]);\n";
  close_out c;
  (List.length sp.sinsns, List.length mats, names, nval)

(* ---- SPIR-V ---- *)

type spop  = { soname : string; sonum : int }
type spen  = { sekind : string; sename : string; seval : int }
type spext = { sxset : string; sxname : string; sxnum : int }

let read_spv path =
  let pv = ref "" and ver = ref (-1, -1) and magic = ref "" in
  let ops = ref [] and ens = ref [] and exs = ref [] in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "format" :: _ -> ()
    | "version" :: a :: b :: _ -> ver := (int_of_string a, int_of_string b)
    | "magic" :: m :: _ -> magic := m
    | "op" :: n :: v :: _ -> ops := { soname = n; sonum = int_of_string v } :: !ops
    | "enum" :: k :: n :: v :: _ ->
      ens := { sekind = k; sename = n; seval = int_of_string v } :: !ens
    | "ext" :: s :: n :: v :: _ ->
      exs := { sxset = s; sxname = n; sxnum = int_of_string v } :: !exs
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  if !pv = "" then die path "no source line; every spec states where it came from";
  if fst !ver < 0 then die path "no version line";
  if !magic = "" then die path "no magic line";
  let ops = List.rev !ops and ens = List.rev !ens and exs = List.rev !exs in
  List.iter (fun o -> List.iter (fun p ->
    if o != p && o.sonum = p.sonum then
      die path (Printf.sprintf "%s and %s both claim opcode %d" o.soname p.soname o.sonum);
    if o != p && o.soname = p.soname then die path (o.soname ^ " listed twice")) ops) ops;
  List.iter (fun e -> List.iter (fun f ->
    if e != f && e.sekind = f.sekind && e.sename = f.sename then
      die path (e.sekind ^ " " ^ e.sename ^ " listed twice")) ens) ens;
  List.iter (fun x -> List.iter (fun y ->
    if x != y && x.sxset = y.sxset && x.sxnum = y.sxnum then
      die path (Printf.sprintf "%s and %s both claim %s %d" x.sxname y.sxname x.sxset x.sxnum)) exs) exs;
  (!pv, !ver, !magic, ops, ens, exs)

let upper = String.uppercase_ascii

let emit_spv hpath cpath prov (maj, min) magic ops ens exs =
  let h = open_out_bin hpath in
  output_string h "/* Generated from spec/spv/ops.spec by gen/ltgen.ml. Do not edit. */\n/* Last warning, and it is not even the last file. */\n\n";
  output_string h "#ifndef LT_SPV_OPS_H\n#define LT_SPV_OPS_H\n\n";
  Printf.fprintf h "#define LT_SPV_MAGIC %su\n" magic;
  Printf.fprintf h "#define LT_SPV_VER   0x00%02X%02X00u\n\n" maj min;
  output_string h "typedef enum {\n";
  List.iter (fun o -> Printf.fprintf h "    LT_SO_%s = %d,\n" (upper o.soname) o.sonum) ops;
  output_string h "} lt_spop_t;\n\ntypedef enum {\n";
  List.iter (fun e ->
    Printf.fprintf h "    LT_SV_%s_%s = %d,\n" (upper e.sekind) (upper e.sename) e.seval) ens;
  output_string h "} lt_spenum_t;\n\ntypedef enum {\n";
  List.iter (fun x -> Printf.fprintf h "    LT_SG_%s = %d,\n" (upper x.sxname) x.sxnum) exs;
  output_string h "} lt_spglsl_t;\n\n#endif\n";
  close_out h;

  let c = open_out_bin cpath in
  output_string c "/* Generated from spec/spv/ops.spec by gen/ltgen.ml. Do not edit. */\n/* You made it to the end of the list. Still no. */\n\n";
  output_string c "#include \"lt_spv.h\"\n\n";
  output_string c "const lt_spi_t lt_spv_ops[] = {\n";
  List.iter (fun o -> Printf.fprintf c "    { %-26s %4uu },\n" ("\"Op" ^ o.soname ^ "\",") o.sonum) ops;
  output_string c "};\n\n";
  output_string c "const uint32_t lt_spv_opn =\n    (uint32_t)(sizeof lt_spv_ops / sizeof lt_spv_ops[0]);\n\n";
  output_string c "const lt_spi_t lt_spv_glsl[] = {\n";
  List.iter (fun x -> Printf.fprintf c "    { %-26s %4uu },\n" ("\"" ^ x.sxname ^ "\",") x.sxnum) exs;
  output_string c "};\n\n";
  output_string c "const uint32_t lt_spv_gln =\n    (uint32_t)(sizeof lt_spv_glsl / sizeof lt_spv_glsl[0]);\n\n";
  Printf.fprintf c "const char *const lt_spv_src = \"%s\";\n" prov;
  close_out c

(* ---- The video BIOS image ---- *)

type vat  = { vanm : string; vaof : int; valn : int }
type vlit = { vlnm : string; vlby : int list }
type vpk  = { vpnm : string; vpsz : int }
type vfl  = { vfpk : string; vfnm : string; vfof : int; vfwd : int }
type vsl  = { vsknd : string; vsix : int; vsnm : string; vsdp : string;
              vsfr : int; vscr : int; vswhy : string; vswant : string }

let read_rom path wcodes =
  let pv = ref "" in
  let ats = ref [] and lts = ref [] and pks = ref [] in
  let fls = ref [] and sls = ref [] and cs = ref [] in
  List.iter (fun w ->
    match w with
    | "source" :: s :: _ -> pv := s
    | "isa" :: _ | "format" :: _ -> ()
    | "at" :: nm :: o :: l :: _ ->
      ats := { vanm = nm; vaof = knum path o; valn = knum path l } :: !ats
    | "lit" :: nm :: (_ :: _ as bs) ->
      lts := { vlnm = nm; vlby = List.map (knum path) bs } :: !lts
    | "packet" :: nm :: sz :: _ -> pks := { vpnm = nm; vpsz = knum path sz } :: !pks
    | "field" :: p :: nm :: o :: wd :: _ ->
      fls := { vfpk = p; vfnm = nm; vfof = knum path o; vfwd = knum path wd } :: !fls
    | "const" :: nm :: v :: _ -> cs := (nm, knum path v) :: !cs
    | "slot" :: k :: i :: nm :: "zero" :: _ ->
      sls := { vsknd = k; vsix = knum path i; vsnm = nm; vsdp = "zero";
               vsfr = 0; vscr = 0; vswhy = ""; vswant = "" } :: !sls
    | "slot" :: k :: i :: nm :: "carry" :: fr :: cr :: _ ->
      sls := { vsknd = k; vsix = knum path i; vsnm = nm; vsdp = "carry";
               vsfr = knum path fr; vscr = knum path cr;
               vswhy = ""; vswant = "" } :: !sls
    | "slot" :: k :: i :: nm :: "refuse" :: c :: wt :: _ ->
      sls := { vsknd = k; vsix = knum path i; vsnm = nm; vsdp = "refuse";
               vsfr = 0; vscr = 0; vswhy = c; vswant = wt } :: !sls
    | "slot" :: _ ->
      die path "a slot is zero, or carry with a revision, or refuse with a code and what was wanted"
    | "lit" :: _ -> die path "a lit is a name and at least one byte"
    | w :: _ -> die path ("unexpected directive " ^ w)
    | [] -> ()) (lines path);
  if !pv = "" then die path "no source line; every format states where it came from";
  let ats = List.rev !ats and lts = List.rev !lts and pks = List.rev !pks in
  let fls = List.rev !fls and sls = List.rev !sls and cs = List.rev !cs in
  List.iter (fun a ->
    if a.vaof < 0 || a.valn < 1 then die path (a.vanm ^ " reads no bytes");
    List.iter (fun b ->
      if a != b && a.vanm = b.vanm then die path (a.vanm ^ " is placed twice");
      if a != b && a.vaof = b.vaof then
        die path (a.vanm ^ " and " ^ b.vanm ^ " claim the same offset")) ats) ats;
  List.iter (fun l ->
    if l.vlby = [] then die path (l.vlnm ^ " is an empty literal");
    List.iter (fun b -> if b < 0 || b > 255 then
      die path (l.vlnm ^ " holds something that is not a byte")) l.vlby;
    match List.find_opt (fun a -> a.vanm = l.vlnm) ats with
    | Some a when a.valn <> List.length l.vlby ->
      die path (l.vlnm ^ " is read as " ^ string_of_int a.valn
                ^ " bytes and the literal is " ^ string_of_int (List.length l.vlby))
    | _ -> ()) lts;
  List.iter (fun p ->
    if p.vpsz < 1 || p.vpsz > 4096 then die path (p.vpnm ^ " has no plausible size")) pks;
  List.iter (fun f ->
    (match List.find_opt (fun p -> p.vpnm = f.vfpk) pks with
     | None -> die path (f.vfnm ^ " belongs to no packet named " ^ f.vfpk)
     | Some p ->
       if f.vfof < 0 || f.vfof + f.vfwd > p.vpsz then
         die path (f.vfpk ^ "." ^ f.vfnm ^ " runs past the end of the packet"));
    if f.vfwd <> 1 && f.vfwd <> 2 && f.vfwd <> 4 && f.vfwd <> 8 then
      die path (f.vfpk ^ "." ^ f.vfnm ^ " is not one, two, four or eight bytes");
    List.iter (fun g ->
      if f != g && f.vfpk = g.vfpk then begin
        if f.vfnm = g.vfnm then die path (f.vfpk ^ " names " ^ f.vfnm ^ " twice");
        if f.vfof < g.vfof + g.vfwd && g.vfof < f.vfof + f.vfwd then
          die path (f.vfpk ^ ": " ^ f.vfnm ^ " and " ^ g.vfnm ^ " overlap")
      end) fls) fls;
  let kind k = List.filter (fun s -> s.vsknd = k) sls in
  List.iter (fun s ->
    if s.vsknd <> "data" && s.vsknd <> "cmd" then
      die path (s.vsnm ^ " is in no master table this format knows");
    if s.vsdp = "refuse"
       && not (List.exists (fun (_, nm, _) -> nm = s.vswhy) wcodes) then
      die path (s.vsnm ^ " refuses with " ^ s.vswhy
                ^ ", which spec/why/codes.spec does not number)")) sls;
  List.iter (fun k ->
    let l = kind k in
    List.iteri (fun i s ->
      if s.vsix <> i then
        die path (Printf.sprintf "%s slot %s is index %d and sits at %d"
                    k s.vsnm s.vsix i)) l;
    List.iter (fun a -> List.iter (fun b ->
      if a != b && a.vsnm = b.vsnm then
        die path (k ^ " names " ^ a.vsnm ^ " twice")) l) l) [ "data"; "cmd" ];
  List.iter (fun (n, _) -> List.iter (fun (m, _) ->
    if n == m then () else if n = m then die path (n ^ " is a constant twice")) cs) cs;
  (!pv, ats, lts, pks, fls, kind "data", kind "cmd", cs)

let emit_rom hpath cpath prov ats lts pks fls dsl csl cs wcodes =
  let up = String.uppercase_ascii in
  let wnum n = match List.find_opt (fun (_, nm, _) -> nm = n) wcodes with
    | Some (v, _, _) -> v
    | None           -> 0 in
  let h = open_out_bin hpath in
  output_string h "/* Generated from spec/reg/vbios.spec by gen/ltgen.ml. Do not edit. */\n";
  output_string h "/* Offsets, so the image is written as bytes and never as a struct. */\n\n";
  output_string h "#ifndef LT_VBIOS_IDS_H\n#define LT_VBIOS_IDS_H\n\n#include <stddef.h>\n#include <stdint.h>\n\n";
  List.iter (fun a ->
    Printf.fprintf h "#define LT_VB_O_%-22s %5uu\n" (up a.vanm) a.vaof;
    Printf.fprintf h "#define LT_VB_N_%-22s %5uu\n" (up a.vanm) a.valn) ats;
  output_string h "\n";
  ignore (List.fold_left (fun o l ->
    Printf.fprintf h "#define LT_VB_L_%-22s %5uu\n" (up l.vlnm) o;
    Printf.fprintf h "#define LT_VB_LN_%-21s %5uu\n" (up l.vlnm)
      (List.length l.vlby);
    o + List.length l.vlby) 0 lts);
  output_string h "\n";
  List.iter (fun p ->
    Printf.fprintf h "#define LT_VB_Z_%-22s %5uu\n" (up p.vpnm) p.vpsz) pks;
  output_string h "\n";
  List.iter (fun f ->
    Printf.fprintf h "#define LT_VB_%-24s 0x%04X%04Xu\n"
      (up (f.vfpk ^ "_" ^ f.vfnm)) f.vfwd f.vfof) fls;
  output_string h "\n";
  List.iter (fun (n, v) ->
    Printf.fprintf h "#define LT_VB_%-24s 0x%08Xu\n" (up n) v) cs;
  output_string h "\n";
  List.iter (fun s ->
    Printf.fprintf h "#define LT_VB_D_%-22s %5uu\n" (up s.vsnm) s.vsix) dsl;
  output_string h "\n";
  List.iter (fun s ->
    Printf.fprintf h "#define LT_VB_C_%-22s %5uu\n" (up s.vsnm) s.vsix) csl;
  Printf.fprintf h "\n#define LT_VB_NDATA %20uu\n" (List.length dsl);
  Printf.fprintf h "#define LT_VB_NCMD  %20uu\n" (List.length csl);
  output_string h "\n#define LT_VB_ZERO    0u\n#define LT_VB_CARRY   1u\n";
  output_string h "#define LT_VB_REFUSE  2u\n";
  output_string h "\ntypedef struct {\n    const char *name;\n    const char *want;\n";
  output_string h "    uint16_t    why;\n    uint8_t     disp;\n    uint8_t     frev;\n";
  output_string h "    uint8_t     crev;\n    uint8_t     pad;\n} lt_vbs_t;\n\n";
  output_string h "extern const lt_vbs_t     lt_vb_data[];\n";
  output_string h "extern const lt_vbs_t     lt_vb_cmd[];\n";
  output_string h "extern const uint8_t      lt_vb_lit[];\n";
  output_string h "extern const uint32_t     lt_vb_litn;\n";
  output_string h "extern const char *const  lt_vb_src;\n";
  output_string h "\n#endif\n";
  close_out h;
  let c = open_out_bin cpath in
  output_string c "/* Generated from spec/reg/vbios.spec by gen/ltgen.ml. Do not edit. */\n";
  output_string c "/* What the image carries, what it leaves out, and why. */\n\n";
  Printf.fprintf c "#include \"%s\"\n\n" (Filename.basename hpath);
  let row s =
    Printf.fprintf c "    { %-32s %-46s %4uu, %s, %2uu, %2uu, 0u },\n"
      ("\"" ^ s.vsnm ^ "\",")
      (if s.vswant = "" then "NULL," else "\"" ^ s.vswant ^ "\",")
      (wnum s.vswhy)
      (match s.vsdp with
       | "carry"  -> "LT_VB_CARRY "
       | "refuse" -> "LT_VB_REFUSE"
       | _        -> "LT_VB_ZERO  ")
      s.vsfr s.vscr in
  output_string c "const lt_vbs_t lt_vb_data[] = {\n";
  List.iter row dsl;
  output_string c "};\n\nconst lt_vbs_t lt_vb_cmd[] = {\n";
  List.iter row csl;
  output_string c "};\n\nconst uint8_t lt_vb_lit[] = {\n";
  List.iter (fun l ->
    output_string c "   ";
    List.iter (fun b -> Printf.fprintf c " 0x%02Xu," b) l.vlby;
    output_string c "\n") lts;
  output_string c "};\n\n";
  output_string c "const uint32_t lt_vb_litn =\n    (uint32_t)(sizeof lt_vb_lit / sizeof lt_vb_lit[0]);\n\n";
  Printf.fprintf c "const char *const lt_vb_src = \"%s\";\n" prov;
  close_out c

let () =
  let prov = ref [] in
  let note isa tab src = prov := (isa, tab, src) :: !prov in

  let (oprov, ocls, oevs) = read_events "spec/obs/events.spec" in
  note "obs" "events" oprov;
  emit_events "tables/obs_ids.h" "tables/obs_ev.c" oprov ocls oevs;
  Printf.printf "ltgen: %d events in %d classes from %s
" (List.length oevs) (List.length ocls) oprov;

  let (wprov, wcodes) = read_why "spec/why/codes.spec" in
  emit_why "tables/why_ids.h" "tables/why_msg.c" wprov wcodes;
  note "why" "codes" wprov;
  Printf.printf "ltgen: %d refusal codes from %s
" (List.length wcodes) wprov;

  let (cprov, clvs, copts, cknbs) = read_cfg "spec/cfg/flags.spec" in
  emit_cfg "tables/cfg_ids.h" "tables/cfg_var.c" cprov clvs copts cknbs;
  note "cfg" "flags" cprov;
  Printf.printf "ltgen: %d optimisations, %d knobs from %s
"
    (List.length copts) (List.length cknbs) cprov;

  let (aprov, abands) = read_abend "spec/why/abend.spec" wcodes in
  emit_abend "tables/abd_ids.h" "tables/abd_msg.c" aprov abands;
  note "why" "abend" aprov;
  Printf.printf "ltgen: %d abend completion codes from %s
"
    (List.length abands) aprov;

  let (kprov, kmj, kmn, kioc, kfld, kcon) = read_kfd "spec/kfd/ioctl.spec" in
  emit_kfd "tables/kfd_ids.h" "tables/kfd_tab.c" kprov kmj kmn kioc kfld kcon;
  note "kfd" "ioctl" kprov;
  Printf.printf "ltgen: %d kfd ioctls, %d fields, %d constants from %s
"
    (List.length kioc) (List.length kfld) (List.length kcon) kprov;

  let (qprov, qpk, qfl, qbt, qcs) = read_aql "spec/kfd/aql.spec" in
  emit_aql "tables/aql_ids.h" "tables/aql_src.c" "LT_AQL_IDS_H" "LT_AQ_"
    qprov qpk qfl qbt qcs;
  note "kfd" "aql" qprov;
  Printf.printf "ltgen: %d aql packets, %d fields from %s\n"
    (List.length qpk) (List.length qfl) qprov;

  let (vprov, vpk, vfl, vbt, vcs) = read_aql "spec/kfd/aqlven.spec" in
  emit_aql "tables/aqlv_ids.h" "tables/aqlv_src.c" "LT_AQLV_IDS_H" "LT_AV_"
    vprov vpk vfl vbt vcs;
  note "kfd" "aqlven" vprov;
  Printf.printf "ltgen: %d vendor packets, %d fields from %s\n"
    (List.length vpk) (List.length vfl) vprov;

  let (aprv, apk, afl, abt, acs) = read_aql "spec/kfd/apert.spec" in
  emit_aql "tables/apert_ids.h" "tables/apert_src.c" "LT_APERT_IDS_H" "LT_AP_"
    aprv apk afl abt acs;
  note "kfd" "apert" aprv;
  Printf.printf "ltgen: %d aperture and event fields from %s\n"
    (List.length afl) aprv;

  let (mprv, mpk, mfl, mbt, mcs) = read_aql "spec/kfd/mmap.spec" in
  emit_aql "tables/mmap_ids.h" "tables/mmap_src.c" "LT_MMAP_IDS_H" "LT_MM_"
    mprv mpk mfl mbt mcs;
  note "kfd" "mmap" mprv;
  Printf.printf "ltgen: %d mmap offset fields from %s\n"
    (List.length mbt + List.length mcs) mprv;

  let (sprov, spk, sfl, sbt, scs) = read_aql "spec/kfd/signal.spec" in
  emit_aql "tables/sig_ids.h" "tables/sig_src.c" "LT_SIG_IDS_H" "LT_SG_"
    sprov spk sfl sbt scs;
  note "kfd" "signal" sprov;
  Printf.printf "ltgen: %d completion signal fields from %s\n"
    (List.length sfl) sprov;

  let (dprov, dpk, dfl, dbt, dcs) = read_aql "spec/kfd/drm.spec" in
  emit_aql "tables/drm_ids.h" "tables/drm_src.c" "LT_DRM_IDS_H" "LT_DR_"
    dprov dpk dfl dbt dcs;
  note "kfd" "drm" dprov;
  Printf.printf "ltgen: %d drm structs, %d fields, %d constants from %s\n"
    (List.length dpk) (List.length dfl) (List.length dcs) dprov;

  let (fprov, fpk, ffl, fbt, fcs) = read_aql "spec/kfd/sysfs.spec" in
  emit_aql "tables/sysfs_ids.h" "tables/sysfs_src.c" "LT_SYSFS_IDS_H" "LT_SF_"
    fprov fpk ffl fbt fcs;
  note "kfd" "sysfs" fprov;
  Printf.printf "ltgen: %d sysfs constants from %s\n" (List.length fcs) fprov;

  let (nprov, npk, nfl, nbt, ncs) = read_aql "spec/kfd/kern.spec" in
  emit_aql "tables/kern_ids.h" "tables/kern_src.c" "LT_KERN_IDS_H" "LT_KN_"
    nprov npk nfl nbt ncs;
  note "kfd" "kern" nprov;
  Printf.printf "ltgen: %d kernel formulae from %s\n" (List.length ncs) nprov;

  let dtags  = read_tags "spec/SOURCES.md" in
  let dgnm   = List.map (fun t -> t.tname) (read_targets "spec/gcn/targets.spec") in
  let dparts = List.filter_map (function "part" :: n :: _ -> Some n | _ -> None)
                 (lines "spec/tt/noc.spec") in
  let dcs    = [ ("kern", ncs); ("sysfs", fcs) ] in
  let (dnprov, dnvd, dnrows) =
    read_devprop "spec/kfd/node.spec" dgnm (List.assoc "amd" dp_vends) dcs dtags in
  let (dtprov, dtvd, dtrows) =
    read_devprop "spec/tt/prop.spec" dparts (List.assoc "tt" dp_vends) dcs dtags in
  if dnvd <> "amd" then die "spec/kfd/node.spec" "vendor is not amd";
  if dtvd <> "tt" then die "spec/tt/prop.spec" "vendor is not tt";
  let dnk = List.length (List.assoc "amd" dp_vends) in
  let drows = List.map (fun r -> { r with dvend = 0; dtgt = r.dtgt + 1 }) dnrows
            @ List.map (fun r -> { r with dvend = 1; dkind = r.dkind + dnk }) dtrows in
  emit_devp "tables/devp_ids.h" "tables/devp_src.c" drows;
  note "kfd" "node" dnprov;
  note "tt" "prop" dtprov;
  Printf.printf "ltgen: %d device property values from %s and %s\n"
    (List.length drows) dnprov dtprov;
  let (mprov, mpk, mfl, mbt, mcs) = read_aql "spec/reg/mes11.spec" in
  emit_aql "tables/mes11_ids.h" "tables/mes11_src.c" "LT_MES11_IDS_H" "LT_ME_"
    mprov mpk mfl mbt mcs;
  note "reg" "mes11" mprov;
  let (qprov, qpk, qfl, qbt, qcs) = read_aql "spec/reg/mqd11.spec" in
  emit_aql "tables/mqd11_ids.h" "tables/mqd11_src.c" "LT_MQD11_IDS_H" "LT_MQ_"
    qprov qpk qfl qbt qcs;
  note "reg" "mqd11" qprov;
  let (dprov, dpk, dfl, dbt, dcs) = read_aql "spec/reg/disc.spec" in
  emit_aql "tables/disc_ids.h" "tables/disc_src.c" "LT_DISC_IDS_H" "LT_DS_"
    dprov dpk dfl dbt dcs;
  note "reg" "disc" dprov;
  let (tprov, tpk, tfl, tbt, tcs) = read_aql "spec/reg/pte.spec" in
  emit_aql "tables/pte_ids.h" "tables/pte_src.c" "LT_PTE_IDS_H" "LT_PT_"
    tprov tpk tfl tbt tcs;
  note "reg" "pte" tprov;
  let (pprov, ppk, pfl, pbt, pcs) = read_aql "spec/reg/pm4.spec" in
  emit_aql "tables/pm4_ids.h" "tables/pm4_src.c" "LT_PM4_IDS_H" "LT_P4_"
    pprov ppk pfl pbt pcs;
  note "reg" "pm4" pprov;
  let (oprov, opk, ofl, obt, ocs) = read_aql "spec/reg/model.spec" in
  emit_aql "tables/model_ids.h" "tables/model_src.c" "LT_MODEL_IDS_H" "LT_MD_"
    oprov opk ofl obt ocs;
  note "reg" "model" oprov;
  let (cprov, cpk, cfl, cbt, ccs) = read_aql "spec/pci/cfg.spec" in
  emit_aql "tables/pci_ids.h" "tables/pci_src.c" "LT_PCI_IDS_H" "LT_PC_"
    cprov cpk cfl cbt ccs;
  note "pci" "cfg" cprov;
  Printf.printf "ltgen: %d config space layouts, %d fields, %d bit fields from %s\n"
    (List.length cpk) (List.length cfl) (List.length cbt) cprov;
  let (eprov, epk, efl, ebt, ecs) = read_aql "spec/pci/dev.spec" in
  emit_aql "tables/pdev_ids.h" "tables/pdev_src.c" "LT_PDEV_IDS_H" "LT_PD_"
    eprov epk efl ebt ecs;
  note "pci" "dev" eprov;
  Printf.printf "ltgen: %d things this device declares from %s\n"
    (List.length ecs) eprov;
  let (tprv, tpk, tfl, tbt, tcs) = read_aql "spec/pci/ttdev.spec" in
  emit_aql "tables/ttdev_ids.h" "tables/ttdev_src.c" "LT_TTDEV_IDS_H" "LT_TP_"
    tprv tpk tfl tbt tcs;
  note "pci" "ttdev" tprv;
  Printf.printf "ltgen: %d things the Tenstorrent device declares from %s\n"
    (List.length tcs) tprv;
  let (lprv, lpk, lfl, lbt, lcs) = read_aql "spec/tt/pcie.spec" in
  emit_aql "tables/ttpci_ids.h" "tables/ttpci_src.c" "LT_TTPCI_IDS_H" "LT_TE_"
    lprv lpk lfl lbt lcs;
  note "tt" "pcie" lprv;
  Printf.printf "ltgen: %d PCI Express tile constants, %d window fields from %s\n"
    (List.length lcs) (List.length lbt) lprv;
  let (nprv, nkd, npt, ntl, nnu, ncs, nbt) = read_noc "spec/tt/noc.spec" in
  emit_noc "tables/noc_ids.h" "tables/noc_src.c" nprv nkd npt ntl nnu ncs nbt;
  note "tt" "noc" nprv;
  Printf.printf "ltgen: %d NoC grids, %d tiles, %d kinds, %d facts from %s\n"
    (List.length npt)
    (List.fold_left (fun a p -> a + p.npw * p.nph) 0 npt)
    (List.length nkd) (List.length ncs + List.length nbt) nprv;
  let (vprov, vats, vlts, vpks, vfls, vdsl, vcsl, vcs) =
    read_rom "spec/reg/vbios.spec" wcodes in
  emit_rom "tables/vbios_ids.h" "tables/vbios_src.c"
    vprov vats vlts vpks vfls vdsl vcsl vcs wcodes;
  note "reg" "vbios" vprov;
  Printf.printf "ltgen: %d vbios offsets, %d structures, %d data slots, %d command slots, %d refused from %s\n"
    (List.length vats) (List.length vpks) (List.length vdsl) (List.length vcsl)
    (List.length (List.filter (fun s -> s.vsdp = "refuse") (vdsl @ vcsl))) vprov;
  Printf.printf "ltgen: %d mes, %d mqd, %d discovery, %d pm4 fields from %s\n"
    (List.length mfl) (List.length qfl) (List.length dfl) (List.length pbt) mprov;
  let rblks = List.map (fun f -> (f, read_reg ("spec/reg/" ^ f ^ ".spec")))
                [ "gc11"; "ih6"; "nbio43"; "mp13"; "smuio13"; "hdp6" ] in
  List.iter (fun (f, b) ->
    emit_reg ("tables/reg_" ^ f ^ ".h") ("tables/reg_" ^ f ^ ".c") b;
    note "reg" f b.rbprov) rblks;
  Printf.printf "ltgen: %d registers in %d blocks from %s\n"
    (List.fold_left (fun n (_, b) -> n + List.length b.rbregs) 0 rblks)
    (List.length rblks) (snd (List.hd rblks)).rbprov;
  let asics = List.map (fun f -> read_asic ("spec/reg/" ^ f ^ ".spec") dcs)
                [ "gfx1100"; "gfx942" ] in
  emit_regids "tables/reg_ids.h" "tables/reg_asic.c" asics;
  List.iter (fun a -> note "reg" a.asnm a.asprov) asics;
  Printf.printf "ltgen: %d asics as block lists\n" (List.length asics);

  let (bprov, bsubs) = read_subst "spec/blas/subst.spec" in
  emit_subst "tables/blas_sub.h" "tables/blas_sub.c" bprov bsubs;
  note "blas" "subst" bprov;
  Printf.printf "ltgen: %d blas substitutions from %s
" (List.length bsubs) bprov;

  let tgts  = read_targets "spec/gcn/targets.spec" in
  emit_tgt "tables/gcn_tgt.h" "spec/gcn/targets.spec" "LT_G_" "LT_GCN_TGT_H"
    "lt_gtgt_t" tgts;
  let specs = [ "spec/gcn/sopp.spec"; "spec/gcn/sop1.spec";
                "spec/gcn/sopc.spec"; "spec/gcn/sopk.spec";
                "spec/gcn/sop2.spec";
                "spec/gcn/vop1.spec"; "spec/gcn/vop2k.spec"; "spec/gcn/vop2.spec";
                "spec/gcn/vopc.spec";
                "spec/gcn/vop3b.spec"; "spec/gcn/vop3.spec";
                "spec/gcn/vop3p.spec"; "spec/gcn/mai.spec";
                "spec/gcn/vop1dpp.spec"; "spec/gcn/vop2dpp.spec";
                "spec/gcn/vopcdpp.spec";
                "spec/gcn/vop1dpp8.spec"; "spec/gcn/vop2dpp8.spec";
                "spec/gcn/vopcdpp8.spec";
                "spec/gcn/vop1sdwa.spec"; "spec/gcn/vop2sdwa.spec";
                "spec/gcn/vopcsdwa.spec";
                "spec/gcn/vopd.spec";
                "spec/gcn/smem.spec";
                "spec/gcn/global.spec"; "spec/gcn/scratch.spec";
                "spec/gcn/flat.spec";
                "spec/gcn/ds.spec"; "spec/gcn/mubuf.spec" ] in
  let fmts  = List.map read_fmt specs in
  List.iter (fun f -> note "gcn" f.fname f.prov) fmts;
  let fids  = field_ids fmts in
  emit_fld "tables/gcn_fld.h" fids;
  let (ni, nx, nr) = emit_tab "tables/gcn_tab.c" tgts fmts fids in
  Printf.printf "ltgen: %d targets, %d formats, %d rows, %d fields, %d gcn instructions, %d index slots\n"
    (List.length tgts) (List.length fmts) nr (List.length fids) ni nx;

  let (pprov, pins) = read_ptx "spec/ptx/base.spec" in
  emit_ptx "tables/ptx_tab.c" pprov pins;
  note "ptx" "base" pprov;
  Printf.printf "ltgen: %d ptx base opcodes from %s\n" (List.length pins) pprov;

  let (iprov, iops, itys, imds, irns, isrs, iods, iscs) = read_ir "spec/ir/ops.spec" in
  emit_ir "tables/ir_ops.h" "tables/ir_ops.c" iprov iops itys imds irns isrs iods iscs;
  let (pmprov, pmord, pmscp, pmfd, pmfs, pmacc) =
    read_memmap "spec/ptx/mem.spec" [] iods iscs in
  emit_memmap "tables/ptx_mem.c" "ptx" "" [] pmprov pmord pmscp pmfd pmfs pmacc;
  Printf.printf "ltgen: %d ptx ordering names, %d scope names from %s
"
    (List.length pmord) (List.length pmscp) pmprov;
  let stg0 = read_targets "spec/sass/targets.spec" in
  let (smprov, smord, smscp, smfd, smfs, smacc) =
    read_memmap "spec/sass/mem.spec" stg0 iods iscs in
  emit_memmap "tables/sass_mem.c" "sass" "LT_S_" stg0 smprov smord smscp smfd
    smfs smacc;
  Printf.printf "ltgen: %d sass ordering names, %d scope names from %s
"
    (List.length smord) (List.length smscp) smprov;
  let mfs = List.sort compare (Array.to_list (Sys.readdir "spec/mm")) in
  let mfs = List.filter (fun f -> Filename.check_suffix f ".litmus") mfs in
  let mts = List.map (fun f -> read_litmus ("spec/mm/" ^ f) iods iscs) mfs in
  let (mnl, mnr, mno, mnc, _) =
    emit_litmus "tables/mm_test.h" "tables/mm_test.c" "latimer" mts in
  Printf.printf "ltgen: %d litmus tests, %d locations, %d registers, %d operations, %d conditions
"
    (List.length mts) mnl mnr mno mnc;
  let (mxprov, mxshs) = read_matrix "spec/ir/matrix.spec" itys in
  let mnms = List.map (fun x -> x.mnm) mxshs in
  emit_matrix "tables/ir_mtx.h" "tables/ir_mtx.c" mxprov itys mxshs;
  note "ir" "matrix" mxprov;
  let (fgprov, fgshs) = read_frag "spec/ir/frag.spec" itys in
  emit_frag "tables/ir_frag.h" "tables/ir_frag.c" fgprov itys fgshs;
  note "ir" "frag" fgprov;
  let (etprov, etts) = read_evtup "spec/x86/evex.spec" in
  let (netn, netr) =
    emit_evtup "tables/x86_evex.h" "tables/x86_evex.c" etprov etts in
  note "x86" "evex" etprov;
  Printf.printf "ltgen: %d evex tuple types, %d scale rows from %s
" netn netr etprov;
  let (lpprov, lpps) = read_lperm "spec/ir/lperm.spec" in
  let pnms = List.map (fun x -> x.pnm) lpps in
  emit_lperm "tables/ir_lprm.h" "tables/ir_lprm.c" lpprov lpps;
  note "ir" "lperm" lpprov;
  Printf.printf "ltgen: %d lane permutations from %s
" (List.length lpps) lpprov;
  Printf.printf "ltgen: %d matrix shapes from %s
" (List.length mxshs) mxprov;
  Printf.printf "ltgen: %d fragment shapes from %s
" (List.length fgshs) fgprov;
  note "ir" "ops" iprov;
  Printf.printf "ltgen: %d ir operations, %d comparison modes, %d rounding modes, %d special registers\n"
    (List.length iops) (List.length imds) (List.length irns)
    (List.length isrs);

  let (sprov, spairs) = read_sregs "spec/ptx/sreg.spec" isrs in
  emit_sregs "tables/ptx_sreg.c" sprov spairs;
  note "ptx" "sreg" sprov;
  Printf.printf "ltgen: %d ptx special registers from %s\n"
    (List.length spairs) sprov;

  let (lprov, lrules, lign) = read_lower "spec/ptx/lower.spec" iops imds irns itys isrs mnms iods iscs wcodes [] in
  emit_lower "tables/ptx_lower.c" "spec/ptx/lower.spec" "lt_ir.h" "ptx" lprov lrules lign fcname [];
  note "ptx" "lower" lprov;
  Printf.printf "ltgen: %d ptx lowering rules from %s, %d ignorable modifiers\n"
    (List.length lrules) lprov (List.length lign);

  let archs = read_archs "spec/ttx/archs.spec" in
  emit_tarch "tables/ttx_arch.h" archs;
  let tspecs = List.map read_ttx
                 (List.map (fun a -> "spec/ttx/" ^ a.aname ^ ".spec") archs) in
  List.iter (fun (a, pv, _, _) -> note "ttx" a pv) tspecs;
  let tlrows = read_ttxlate "spec/ttx/late.spec" in
  tlcheck "spec/ttx/late.spec" archs tspecs tlrows;
  emit_ttxlate "tables/ttx_late.c" archs tlrows;
  Printf.printf "ltgen: %d tensix rows on what is not ready next cycle\n"
    (List.length tlrows);
  let tfids = tlowf "spec/ttx/lower.spec" tspecs in
  emit_tfld "tables/ttx_fld.h" tfids;
  let nt = emit_ttx "tables/ttx_tab.c" archs tspecs tfids in
  Printf.printf "ltgen: %d tensix architectures, %d ttx instructions, %d fields\n"
    (List.length archs) nt (List.length tfids);

  let (stprov, stflds, stfmts) = read_state "spec/ttx/state.spec" in
  let (nst, ncv) =
    emit_state "tables/ttx_state.h" "tables/ttx_state.c" archs stprov stflds stfmts in
  note "ttx" "state" stprov;
  Printf.printf "ltgen: %d tensix state fields, %d dst conversions from %s\n"
    nst ncv stprov;

  let (tprov, trules, tign) = read_lower "spec/ttx/lower.spec" iops imds irns itys isrs mnms iods iscs wcodes [] in
  emit_lower "tables/ttx_lower.c" "spec/ttx/lower.spec" "lt_ttx.h" "ttx"
    tprov trules tign tfcname tfids;
  note "ttx" "lower" tprov;
  Printf.printf "ltgen: %d ttx lowering rules from %s\n" (List.length trules) tprov;

  let stg = stg0 in
  emit_tgt "tables/sass_tgt.h" "spec/sass/targets.spec" "LT_S_" "LT_SASS_TGT_H"
    "lt_stgt_t" stg;
  let sp = read_sass "spec/sass/sm70.spec" in
  let (pprov, pins, pvals, pflds) = read_probed "spec/sass/sm70p.spec" in
  let sp = { sp with sinsns = sp.sinsns @ pins; svals = sp.svals @ pvals } in
  let sp = { sp with sinsns =
      sfmerge "spec/sass/sm70p.spec" sp.sprov pprov sp.sinsns pins pflds } in
  let (si, sm, snames, nval) =
    emit_sass "tables/sass_tab.c" "tables/sass_fld.h" stg sp pprov pins in
  note "sass" "sm70" sp.sprov;
  note "sass" "sm70p" pprov;
  Printf.printf "ltgen: %d sass targets, %d instructions, %d match entries, %d field names from %s
"
    (List.length stg) si sm (List.length snames) sp.sprov;
  Printf.printf "ltgen: %d sass field value names, %d fields unnamed
" nval
    (List.length (List.filter (fun v -> v.vkind = "unnamed") sp.svals));
  Printf.printf "ltgen: %d sass instructions take a field from %s
"
    (List.length pflds) pprov;

  let (nprov, npairs) = read_sregs "spec/sass/sregs.spec" isrs in
  emit_ssrg "tables/sass_sreg.c" nprov npairs;
  note "sass" "sregs" nprov;
  Printf.printf "ltgen: %d sass special registers from %s
" (List.length npairs) nprov;

  let (nprov2, nnotes) = read_notes "spec/nv/notes.spec" in
  emit_notes "tables/nv_note.c" nprov2 nnotes;
  note "nv" "notes" nprov2;
  Printf.printf "ltgen: %d cubin notes from %s
" (List.length nnotes) nprov2;

  let (aprov, aaccs, adfo, adfs) = read_nvacc "spec/nv/mem.spec" iods iscs in
  emit_nvacc "tables/nv_mem.c" aprov aaccs adfo adfs;
  note "nv" "mem" aprov;
  Printf.printf "ltgen: %d nv access strengths from %s
" (List.length aaccs) aprov;

  let (vprov, vpk, vfl, vbt, vcs) = read_aql "spec/nv/vmm.spec" in
  emit_aql "tables/vmm_ids.h" "tables/vmm_src.c" "LT_VMM_IDS_H" "LT_VM_"
    vprov vpk vfl vbt vcs;
  note "nv" "vmm" vprov;
  Printf.printf "ltgen: %d driver allocator constants from %s\n"
    (List.length vcs) vprov;

  let (cprov, cpairs) = read_cbank "spec/sass/cbank.spec" isrs in
  emit_cbank "tables/sass_cbank.c" cprov cpairs;
  note "sass" "cbank" cprov;
  Printf.printf "ltgen: %d constant bank entries from %s
" (List.length cpairs) cprov;

  let (mprov, mrules, mign) = read_lower "spec/sass/lower.spec" iops imds irns itys isrs mnms iods iscs wcodes [] in
  emit_lower "tables/sass_lower.c" "spec/sass/lower.spec" "lt_sass.h" "sass"
    mprov mrules mign sfid_of snames;
  note "sass" "lower" mprov;
  Printf.printf "ltgen: %d sass lowering rules from %s
" (List.length mrules) mprov;

  let (vprov, vver, vmagic, vops, vens, vexs) = read_spv "spec/spv/ops.spec" in
  emit_spv "tables/spv_ops.h" "tables/spv_ops.c" vprov vver vmagic vops vens vexs;
  note "spv" "ops" vprov;
  Printf.printf "ltgen: %d spir-v opcodes, %d enumerants, %d extended instructions from %s
"
    (List.length vops) (List.length vens) (List.length vexs) vprov;

  let (omprov, omds, omss, omus) = read_opmod "spec/gcn/opmod.spec" tgts fids pnms in
  emit_opmod "tables/gcn_opmod.h" "tables/gcn_opmod.c" omprov omds omss omus;
  note "gcn" "opmod" omprov;
  Printf.printf "ltgen: %d dpp control ranges, %d sub-dword selects from %s
"
    (List.length omds) (List.length omss) omprov;
  let (gprov, grules, gign) = read_lower "spec/gcn/lower.spec" iops imds irns itys isrs mnms iods iscs wcodes tgts in
  List.iter (fun r ->
    if r.lfmt && not (List.exists (fun f -> f.fname = r.lbase) fmts) then
      die "spec/gcn/lower.spec" ("refuse @" ^ r.lbase ^ " names no format")) grules;
  emit_lower "tables/gcn_lower.c" "spec/gcn/lower.spec" "lt_gcn.h" "gcn" gprov grules gign fcname fids;
  note "gcn" "lower" gprov;
  Printf.printf "ltgen: %d gcn lowering rules from %s\n" (List.length grules) gprov;

  let (gmprov, gmrows, gmaccs) = read_gcnmem "spec/gcn/mem.spec" iods iscs in
  gmcheck "spec/gcn/mem.spec" tgts fmts grules gmrows;
  gacheck "spec/gcn/mem.spec" tgts gmaccs;
  emit_gcnmem "tables/gcn_mem.c" tgts gmprov gmrows gmaccs;
  note "gcn" "mem" gmprov;
  Printf.printf "ltgen: %d gcn fence rows, %d access rows from %s
" (List.length gmrows) (List.length gmaccs) gmprov;

  let (oprov, olit, osg, ovb, ovg, onms) = read_opnd "spec/gcn/opnd.spec" in
  emit_opnd "tables/gcn_opnd.c" "spec/gcn/opnd.spec" oprov tgts olit osg ovb ovg onms;
  note "gcn" "opnd" oprov;
  Printf.printf "ltgen: %d gcn operand names from %s
" (List.length onms) oprov;

  let (wcs, wfs, wws) = read_gcnwait "spec/gcn/wait.spec" in
  gwcheck "spec/gcn/wait.spec" tgts wcs wfs wws;
  emit_gcnwait "tables/gcn_wait.c" tgts wcs wfs wws;
  Printf.printf "ltgen: %d gcn counters, %d feeds, %d waits\n"
    (List.length wcs) (List.length wfs) (List.length wws);

  let (kprov, kpairs) = read_kinds "spec/gcn/kinds.spec" in
  emit_kinds "tables/gcn_kind.c" "spec/gcn/kinds.spec" kprov kpairs;
  note "gcn" "kinds" kprov;
  Printf.printf "ltgen: %d kernel argument kinds from %s\n" (List.length kpairs) kprov;

  let rows = List.rev !prov in
  emit_prov "tables/prov.c" rows;
  Printf.printf "ltgen: %d tables name where they came from\n" (List.length rows)
