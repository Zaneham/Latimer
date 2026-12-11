# Latimer.

CC       := gcc
NASM     := nasm

CSTK     := $(shell $(CC) --version 2>/dev/null | grep -qi clang || echo -Wstack-usage=4096 -Wno-error=stack-usage=)
CWARN    := -Wall -Wextra -pedantic -Werror -Wshadow -Wstrict-prototypes \
            -Wmissing-prototypes -Wformat=2 -Wundef -Wcast-align \
            -Wnull-dereference -Wconversion -Wold-style-definition \
            -Wdouble-promotion -Wswitch-enum -Wredundant-decls -Wwrite-strings \
            $(CSTK)

# A toolchain whose assert is not noreturn cannot see that an assertion guards
# what follows it, so the two warnings that depend on that stay warnings there.
ASRT     := $(shell printf '\043include <assert.h>\nint f(int x);\nint f(int x) { if (x) return 1; assert(0); }\n' | $(CC) -std=c99 -Werror=return-type -x c -S -o - - >/dev/null 2>&1 && echo stops)
ifneq ($(ASRT),stops)
  CWARN  += -Wno-error=null-dereference -Wno-error=array-bounds
endif

CFLAGS   := -std=c99 -O2 $(CWARN) -Iinclude -Itables -MMD -MP
LDFLAGS  :=
LDLIBS   := -lm
NETLIBS  :=
THRLIBS  :=

ifeq ($(OS),Windows_NT)
  NASMFMT   := win64
  NASMFLAGS := -DLT_WIN64
  EXE       := .exe
  NETLIBS   := -lws2_32
  LNRPATH   :=
else
  NASMFMT   := elf64
  NASMFLAGS :=
  EXE       :=
  CFLAGS    += -fPIE -fstack-protector-strong
  LDLIBS    += -ldl
  THRLIBS   := -lpthread
  ifneq ($(shell uname -s),Darwin)
    LDFLAGS += -pie
  endif
  LNRPATH   := -Wl,-rpath,'$$ORIGIN'
endif

NASMFLAGS += -f $(NASMFMT) -Iasm/x86/ -g

# The doctor's AMD arm needs ROCm. Where hipconfig is on PATH, build it in;
# otherwise the arm compiles out and the doctor says so plainly.
HIPCFG := $(shell command -v hipconfig 2>/dev/null)
ifneq ($(HIPCFG),)
  ROCMPATH := $(shell hipconfig -R 2>/dev/null)
  ROCMPATH := $(if $(ROCMPATH),$(ROCMPATH),/opt/rocm)
  ROCMCF   := -DLT_ROCM -I$(ROCMPATH)/include
  ROCMLIB  := -L$(ROCMPATH)/lib -lamdhip64 -lhsa-runtime64
endif

CSRC := $(shell find src tables -name '*.c' 2>/dev/null)
ifeq ($(shell uname -m),x86_64)
  ASRC := $(wildcard asm/x86/*.asm)
else
  ASRC :=
endif
FSRC := $(wildcard tests/fuzz/*.c)
TSRC := $(wildcard tests/*.c) $(filter-out tests/fuzz/ltfmain.c,$(FSRC))

OBJ  := $(patsubst %,obj/%.o,$(basename $(CSRC) $(ASRC)))
TOBJ := $(patsubst %,obj/%.o,$(basename $(TSRC)))
LOBJ := $(patsubst %,obj/%.o,$(basename $(CSRC)))
AOBJ := $(patsubst %,obj/%.o,$(basename $(ASRC)))

SHIMOBJ := obj/src/dev/api/lt_crt.o obj/src/dev/api/lt_dev.o \
           obj/src/dev/api/lt_ent.o obj/src/dev/api/lt_hsa.o \
           obj/src/blas/lt_cbl.o $(filter obj/src/dev/ioc/%,$(LOBJ))
CKOBJ   := $(filter-out $(SHIMOBJ),$(LOBJ))
FOBJ := $(patsubst %,obj/%.o,$(basename $(FSRC)))
DEP  := $(patsubst %,obj/%.d,$(basename $(CSRC) $(TSRC) $(FSRC)))
DEP  += $(patsubst %,obj/pic/%.d,$(basename $(CSRC)))

TARGET  := latimer$(EXE)
TRUNNER := trunner$(EXE)
FUZZER  := ltfuzz$(EXE)

ifeq ($(OS),Windows_NT)
  SHIM    := nvcuda.dll
  SHIMDEF := src/dev/api/latimer.def
  HSASHIM := hsa-runtime64.dll
  HSADEF  := src/dev/api/hsa.def
  CRTSHIM := cudart64_12.dll
  CRTDEF  := src/dev/api/cudart.def
  CBLSHIM := cublas64_12.dll
  CBLDEF  := src/dev/api/cublas.def
  PICFLAG :=
  SONAME  :=
  HSANAME :=
  CRTNAME :=
  CBLNAME :=
else
  SHIM    := libcuda.so.1
  SHIMDEF :=
  HSASHIM := libhsa-runtime64.so
  HSADEF  :=
  CRTSHIM := libcudart.so.12
  CRTDEF  :=
  CBLSHIM := libcublas.so.12
  CBLDEF  :=
  PICFLAG := -fPIC
  SONAME  := -Wl,-soname,libcuda.so.1
  HSANAME := -Wl,-soname,libhsa-runtime64.so
  CRTNAME := -Wl,-soname,libcudart.so.12
  CBLNAME := -Wl,-soname,libcublas.so.12
endif

POBJ := $(patsubst %,obj/pic/%.o,$(basename $(CSRC)))

.PHONY: optchk benchmark xstat ltmm herd all clean gen regen test gst assay layers sources cites rules litmus fuzz spvdif shim hsashim crtshim cblshim passing rocr rocrun lobj mkcub scan gcover amdrt nvdump agree xdump ltz zrun zexec zbits zwave hwrun sdump nvpack ltrace ltdbg ltrt ltx ltapi nvx nvo corpus gcorpus pcover pcorpus tcover mlrun nvload nvfire nvsift blas ltblas latimer ltdemo ltvmm vmprobe ltcrt crtprb fatprb fatx ltas sprobe gas tscover tcorpus ltrun check doctor run help quick install uninstall wasm web web-ts web-samples web-check web-test web-serve
all: $(OBJ) ltrun$(EXE) $(TARGET) ltrace$(EXE) ltdbg$(EXE) ltas$(EXE) scan$(EXE) \
     $(SHIM) $(CRTSHIM) $(CBLSHIM) $(HSASHIM)
	@echo
	@echo "  make install                    put latimer on your PATH, under PREFIX, default /usr/local"
	@echo "  make test                       every test, each in its own process"
	@echo "  make help                       every target, grouped by what it is for"
	@echo

obj/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -Itests -Itests/fuzz -c -o $@ $<

obj/pic/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(PICFLAG) -DLT_SHIM -c -o $@ $<

mkcub: mkcub$(EXE)

mkcub$(EXE): pythia/tools/mkcub.c
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

vmprobe: vmprobe$(EXE)

vmprobe$(EXE): pythia/tools/vmprobe.c
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

nvpack: nvpack$(EXE)

nvpack$(EXE): pythia/tools/nvpack.c $(LOBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

sdump: sdump$(EXE)

sdump$(EXE): pythia/tools/sdump.c $(LOBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

agree: agree$(EXE)

agree$(EXE): tools/agree.c
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

xdump: xdump$(EXE)

xdump$(EXE): tools/xdump.c $(LOBJ) $(AOBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

nvdump: nvdump$(EXE)

nvdump$(EXE): pythia/tools/nvdump.c $(LOBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

hwrun: hwrun$(EXE)

hwrun$(EXE): tools/hwrun.c
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

mlrun: mlrun$(EXE)

mlrun$(EXE): tools/mlrun.c
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

scan: scan$(EXE)

scan$(EXE): tools/scan.c $(LOBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

xstat: xstat$(EXE)

xstat$(EXE): tools/xstat.c $(LOBJ) $(AOBJ) obj/tests/fuzz/ltfgen.o
	$(CC) $(CFLAGS) -Itests/fuzz -o $@ $^ $(LDLIBS)
ltas: ltas$(EXE)

ltas$(EXE): tools/ltas.c $(LOBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

ltapi: ltapi$(EXE)

ltapi$(EXE): tools/ltapi.c $(LOBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

ltblas: ltblas$(EXE)

ltblas$(EXE): tools/ltblas.c $(LOBJ) $(AOBJ)
	$(CC) $(CFLAGS) -ffp-contract=off -o $@ $^ $(LDLIBS)

litmus: ltmm$(EXE)
	./ltmm$(EXE)

ltmm: ltmm$(EXE)

ltmm$(EXE): tools/ltmm.c $(LOBJ) $(AOBJ)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

gcover: scan$(EXE)
	@mkdir -p obj
	@ls obj/gcx/*.hsaco tests/*.hsaco 2>/dev/null > obj/gcx.lst || true
	./scan$(EXE) -f obj/gcx.lst

gcorpus:
	@sh tools/gcorpus.sh obj/gcx

pcover: scan$(EXE)
	@mkdir -p obj
	@ls obj/pcx/*.ptx obj/corpus/*.ptx tools/*.ptx 2>/dev/null > obj/pcx.lst || true
	./scan$(EXE) -f obj/pcx.lst

pcorpus:
	@sh tools/pcorpus.sh obj/pcx

tscover: scan$(EXE)
	@mkdir -p obj
	@ls obj/tcx/*.bin 2>/dev/null > obj/tcx.lst || true
	./scan$(EXE) -a wormhole -f obj/tcx.lst

tcorpus:
	@sh tools/tcorpus.sh obj/tcx

ltz: ltz$(EXE)

ltz$(EXE): tools/ltz.c $(LOBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

Z390 ?=
ifeq ($(OS),Windows_NT)
  ZMAC := $(shell cygpath -w $(CURDIR)/asm/z/mac)
  ZASM  = cmd //c "bat\asmlg.bat $(1) sysmac(+$(ZMAC))"
else
  ZMAC := $(CURDIR)/asm/z/mac
  ZASM  = bash/asmlg $(1) "sysmac(+$(ZMAC))"
endif

zrun: ltz$(EXE)
	@test -n "$(Z390)" || { echo "$@: set Z390= to a z390 install"; exit 1; }
	@./ltz$(EXE) obj/corpus/rv64_vadd.cubin vadd > $(Z390)/LTZK.MLC
	@cd $(Z390) && cmd //c "bat\\asmlg.bat LTZK sysmac(+$(ZMAC))" | tail -2
	@rm -f $(Z390)/LTZK.390 $(Z390)/LTZK.ERR $(Z390)/LTZK.LOG $(Z390)/LTZK.LST \
	       $(Z390)/LTZK.OBJ $(Z390)/LTZK.PRN $(Z390)/LTZK.MLC $(Z390)/LTZK.BAL

zexec:
	@test -n "$(Z390)" || { echo "$@: set Z390= to a z390 install"; exit 1; }
	@cp asm/z/exec/ltzexec.mlc $(Z390)/LTZEXEC.MLC
	@cd $(Z390) && cmd //c "bat\\asmlg.bat LTZEXEC sysmac(+$(ZMAC))" | tail -3
	@rm -f $(Z390)/LTZEXEC.390 $(Z390)/LTZEXEC.ERR $(Z390)/LTZEXEC.LOG \
	       $(Z390)/LTZEXEC.LST $(Z390)/LTZEXEC.OBJ $(Z390)/LTZEXEC.PRN \
	       $(Z390)/LTZEXEC.MLC

zbits:
	@test -n "$(Z390)" || { echo "$@: set Z390= to a z390 install"; exit 1; }
	@cp asm/z/exec/ltzbits.mlc $(Z390)/LTZBITS.MLC
	@cd $(Z390) && cmd //c "bat\\asmlg.bat LTZBITS sysmac(+$(ZMAC))" | tail -3
	@rm -f $(Z390)/LTZBITS.390 $(Z390)/LTZBITS.ERR $(Z390)/LTZBITS.LOG \
	       $(Z390)/LTZBITS.LST $(Z390)/LTZBITS.OBJ $(Z390)/LTZBITS.PRN \
	       $(Z390)/LTZBITS.MLC

zwave:
	@test -n "$(Z390)" || { echo "$@: set Z390= to a z390 install"; exit 1; }
	@cp asm/z/exec/ltzwave.mlc $(Z390)/LTZWAVE.MLC
	@cd $(Z390) && cmd //c "bat\\asmlg.bat LTZWAVE sysmac(+$(ZMAC))" | tail -3
	@rm -f $(Z390)/LTZWAVE.390 $(Z390)/LTZWAVE.ERR $(Z390)/LTZWAVE.LOG \
	       $(Z390)/LTZWAVE.LST $(Z390)/LTZWAVE.OBJ $(Z390)/LTZWAVE.PRN \
	       $(Z390)/LTZWAVE.MLC

amdrt: tools/amdrt.c $(CKOBJ)
	hipcc -x c -std=gnu99 -O2 -Iinclude -Itables -c $< -o obj/amdrt.o
	hipcc -o $@ obj/amdrt.o $(CKOBJ) -lm

ltrace: ltrace$(EXE)

ltrace$(EXE): tools/ltrace.c $(LOBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

ltdbg: ltdbg$(EXE)

ltdbg$(EXE): tools/ltdbg.c $(LOBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS) $(NETLIBS)

ltx: ltx$(EXE)

ltx$(EXE): tools/ltx.c $(LOBJ)
	@mkdir -p obj/ltx
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

ltrt: ltrt$(EXE)

ltrt$(EXE): tools/ltrt.c $(LOBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

nvx: pythia/gen/nvx3000$(EXE) mkcub$(EXE) sdump$(EXE)
	./pythia/gen/nvx3000$(EXE)

nvo: pythia/gen/nvo5000$(EXE) mkcub$(EXE) sdump$(EXE)
	@test -n "$(BOOTH)" || { echo "nvo: set BOOTH= to a built Booth checkout"; exit 1; }
	@mkdir -p obj/nvo
	./pythia/gen/nvo5000$(EXE) --booth $(BOOTH) --ocamlc "$(OCAMLCR)"

pythia/gen/nvo5000$(EXE): pythia/gen/nvo5000.ml pythia/gen/nvgard.ml
	$(OCAMLRUN) -I pythia/gen -o $@ pythia/gen/nvgard.ml pythia/gen/nvo5000.ml
	@rm -f pythia/gen/nvo5000.cmi pythia/gen/nvo5000.cmx pythia/gen/nvo5000.o
	@rm -f pythia/gen/nvgard.cmi pythia/gen/nvgard.cmx pythia/gen/nvgard.o

BLASK := saxpy sscal scopy sswap srot sdot sasum snrm2 isamax sgemm hgemm strsm
BKOBJ = $(BOOTH)/src/ocaml/_build/default

blas:
	@test -n "$(BOOTH)" || { echo "blas: set BOOTH= to a built Booth checkout"; exit 1; }
	@mkdir -p blas/obj
	@for k in $(BLASK); do 	  $(OCAMLCR) -bin-annot -I $(BKOBJ)/.kernel.objs/byte 	    -c blas/ocaml/$${k}_k.ml || exit 1; 	  mv blas/ocaml/$${k}_k.cmi blas/ocaml/$${k}_k.cmo blas/ocaml/$${k}_k.cmt blas/obj/; 	  $(BKOBJ)/kcomp.exe blas/obj/$${k}_k.cmt -o blas/obj/$${k}.bir || exit 1; 	  $(BOOTH)/kath.exe --bir-in --nvidia-ptx blas/obj/$${k}.bir 	    -o blas/obj/$${k}.ptx || exit 1; 	done
	@echo "blas: $(words $(BLASK)) kernels from $(BOOTH)"

corpus: pythia/gen/nvx3000$(EXE) mkcub$(EXE) sdump$(EXE)
	./pythia/gen/nvx3000$(EXE) spec/sass/corpus.spec

pythia/gen/nvx3000$(EXE): pythia/gen/nvx3000.ml pythia/gen/nvgard.ml
	$(OCAMLRUN) -I pythia/gen -o $@ pythia/gen/nvgard.ml pythia/gen/nvx3000.ml
	@rm -f pythia/gen/nvx3000.cmi pythia/gen/nvx3000.cmx pythia/gen/nvx3000.o
	@rm -f pythia/gen/nvgard.cmi pythia/gen/nvgard.cmx pythia/gen/nvgard.o

nvload: nvload$(EXE)

nvload$(EXE): pythia/tools/nvload.c
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

nvfire: nvfire$(EXE)

nvfire$(EXE): pythia/tools/nvfire.c
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS) $(THRLIBS)

sprobe: sprobe$(EXE)

sprobe$(EXE): pythia/tools/sprobe.c $(LOBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS) $(THRLIBS)

nvsift: pythia/gen/nvs4000$(EXE) mkcub$(EXE) sdump$(EXE) nvload$(EXE) nvfire$(EXE) nvpack$(EXE)
	./pythia/gen/nvs4000$(EXE) $(if $(BOOTH),--booth $(BOOTH)) $(SIFT)

pythia/gen/nvs4000$(EXE): pythia/gen/nvs4000.ml pythia/gen/nvgard.ml
	$(OCAMLRUN) -I pythia/gen -o $@ pythia/gen/nvgard.ml pythia/gen/nvs4000.ml
	@rm -f pythia/gen/nvs4000.cmi pythia/gen/nvs4000.cmx pythia/gen/nvs4000.o
	@rm -f pythia/gen/nvgard.cmi pythia/gen/nvgard.cmx pythia/gen/nvgard.o

latimer: $(TARGET) $(SHIM)

$(TARGET): tools/latimer.c tools/hdet.c
	$(CC) $(CFLAGS) $(ROCMCF) $(LNRPATH) -o $@ tools/latimer.c tools/hdet.c \
	    $(LDLIBS) $(ROCMLIB)

ltrun: ltrun$(EXE)

ltrun$(EXE): tools/ltrun.c tools/hdet.c $(CKOBJ) $(AOBJ)
	$(CC) $(CFLAGS) $(ROCMCF) -o $@ $^ $(LDLIBS) $(ROCMLIB)

check doctor: ltrun$(EXE)
	./ltrun$(EXE) --check

run: ltrun$(EXE)
	./ltrun$(EXE) $(RUN)

ltdemo: ltdemo$(EXE)

ltdemo$(EXE): tools/ltdemo.c
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

ltvmm: ltvmm$(EXE)

ltvmm$(EXE): tools/ltvmm.c
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

ltcrt: ltcrt$(EXE)

ltcrt$(EXE): tools/ltcrt.c
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

crtprb: crtprb$(EXE)

crtprb$(EXE): tools/crtprb.c
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

fatprb: fatprb$(EXE)

fatprb$(EXE): tools/fatprb.c $(LOBJ) $(AOBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

fatx: fatx$(EXE)

fatx$(EXE): tools/fatx.c $(LOBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

shim: $(SHIM)

hsashim: $(HSASHIM)

$(HSASHIM): $(POBJ)
	$(CC) -shared $(HSANAME) -o $@ $^ $(HSADEF) $(LDLIBS)

crtshim: $(CRTSHIM)

cblshim: $(CBLSHIM)

ifeq ($(OS),Windows_NT)

$(SHIM): $(POBJ) obj/nvcuda.def
	$(CC) -shared -o $@ $(POBJ) obj/nvcuda.def $(LDLIBS)

$(CRTSHIM): obj/cudart.def $(SHIM)
	$(CC) -shared -o $@ obj/cudart.def

$(CBLSHIM): obj/cublas.def $(SHIM)
	$(CC) -shared -o $@ obj/cublas.def

obj/nvcuda.def: $(SHIMDEF) $(CRTDEF) $(CBLDEF)
	@mkdir -p obj
	@printf 'EXPORTS\n' > $@
	@cat $(SHIMDEF) $(CRTDEF) $(CBLDEF) | grep -v '^EXPORTS' \
	    | sed 's/[[:space:]]*$$//' | grep . | sort -u >> $@

obj/cudart.def: $(CRTDEF)
	@mkdir -p obj
	@printf 'EXPORTS\n' > $@
	@grep -v '^EXPORTS' $< | sed 's/[[:space:]]*$$//' | grep . | sort -u \
	    | sed 's/^\(.*\)$$/\1 = nvcuda.\1/' >> $@

obj/cublas.def: $(CBLDEF)
	@mkdir -p obj
	@printf 'EXPORTS\n' > $@
	@grep -v '^EXPORTS' $< | sed 's/[[:space:]]*$$//' | grep . | sort -u \
	    | sed 's/^\(.*\)$$/\1 = nvcuda.\1/' >> $@

else

$(SHIM): $(POBJ)
	$(CC) -shared $(SONAME) -o $@ $^ $(SHIMDEF) $(LDLIBS)

$(CRTSHIM): $(POBJ)
	$(CC) -shared $(CRTNAME) -o $@ $^ $(CRTDEF) $(LDLIBS)

$(CBLSHIM): $(POBJ)
	$(CC) -shared $(CBLNAME) -o $@ $^ $(CBLDEF) $(LDLIBS)

endif

# Palare as an LD_PRELOAD, Linux only. The map keeps every Latimer symbol
# private so the real hsa-runtime64 is the one the program reaches.
PASSING := libpassing.so
ROCMDIR := $(if $(ROCMPATH),$(ROCMPATH),/opt/rocm)

ifneq ($(OS),Windows_NT)
latimer: $(PASSING)
all: $(PASSING)
endif

passing: $(PASSING)

$(PASSING): $(POBJ) src/dev/ioc/passing.map
	$(CC) -shared -Wl,-soname,$(PASSING) -Wl,--version-script=src/dev/ioc/passing.map \
	    -o $@ $(POBJ) $(LDLIBS) $(THRLIBS)

rocr: obj/rocr$(EXE)

obj/rocr$(EXE): tools/rocr.c
	@mkdir -p obj
	$(CC) -std=c99 -O2 -Wall -Wextra -I$(ROCMDIR)/include/hsa -I$(ROCMDIR)/include -o $@ $< -L$(ROCMDIR)/lib -Wl,-rpath,$(ROCMDIR)/lib -lhsa-runtime64

rocrun: $(PASSING) obj/rocr$(EXE)
	LD_PRELOAD=./$(PASSING) LT_LAENE=gfx942:host LT_TRACE=1 ./obj/rocr$(EXE) tests/kernels/tri_vadd_942.hsaco

obj/%.o: %.asm
	@mkdir -p $(dir $@)
	$(NASM) $(NASMFLAGS) -o $@ $<

# ocamlopt directly if it is on PATH, otherwise through opam. Only needed
# when a spec changes, since tables/ is checked in.
OCAMLOPT := $(shell command -v ocamlopt 2>/dev/null)
ifeq ($(OCAMLOPT),)
  OCAMLOPT := $(shell command -v opam >/dev/null 2>&1 && echo 'opam exec -- ocamlopt')
endif

OCAMLC := $(shell command -v ocamlc 2>/dev/null)
ifeq ($(OCAMLC),)
  OCAMLC := $(shell command -v opam >/dev/null 2>&1 && echo 'opam exec -- ocamlc')
endif

# The helper binaries under gen/ are built by rules that run whether or not
# OCaml is here, so the compiler names itself when it is missing rather than
# expanding to nothing and handing the shell a bare -o.

ifeq ($(OCAMLOPT),)
  OCAMLRUN := echo "needs ocamlopt or opam on PATH, and tables/ is checked in so this is only needed if a spec changed" >&2; false
  OCAMLCR  := $(OCAMLRUN)
else
  OCAMLRUN := $(OCAMLOPT)
  OCAMLCR  := $(OCAMLC)
endif

# Booth, for the OCaml sourced probes. Its kernel subset is what ocamlc
# checks a probe against and its PTX back end is what the driver is handed.
BOOTH ?=

ifeq ($(OCAMLOPT),)
gen herd:
	@echo "$@: no ocamlopt and no opam on PATH."
	@echo "     tables/ is checked in, so this is only needed if a spec changed."
	@false
else
gen:
	$(OCAMLOPT) -o gen/ltgen$(EXE) gen/ltgen.ml
	./gen/ltgen$(EXE)
	$(OCAMLOPT) -o gen/ltherd$(EXE) gen/ltherd.ml
	./gen/ltherd$(EXE) -q -emit tables/mm_allow.c
	@rm -f gen/ltgen.cmi gen/ltgen.cmx gen/ltgen.o
	@rm -f gen/ltherd.cmi gen/ltherd.cmx gen/ltherd.o

herd:
	$(OCAMLOPT) -o gen/ltherd$(EXE) gen/ltherd.ml
	@rm -f gen/ltherd.cmi gen/ltherd.cmx gen/ltherd.o
	./gen/ltherd$(EXE)
endif

# ---- Install ----

PREFIX  ?= /usr/local
BINDIR   = $(DESTDIR)$(PREFIX)/bin
LTDIR    = $(DESTDIR)$(PREFIX)/lib/latimer
INSTOOL := $(addsuffix $(EXE),latimer ltrun ltrace ltdbg ltas scan)
INSTLIB := $(SHIM) $(CRTSHIM) $(CBLSHIM) $(HSASHIM)
INSTKRN := $(addprefix tests/kernels/tri_vadd.,cubin hsaco ptx)
ifneq ($(OS),Windows_NT)
  INSTLIB += $(PASSING)
endif

install:
	install -d $(LTDIR)/tests/kernels
	install -m 755 $(INSTOOL) $(INSTLIB) $(LTDIR)/
	install -m 644 $(INSTKRN) $(LTDIR)/tests/kernels/
ifneq ($(OS),Windows_NT)
	install -d $(BINDIR)
	ln -sf ../lib/latimer/latimer $(BINDIR)/latimer
else
	@echo "latimer is in $(LTDIR), put that folder on your PATH"
endif

uninstall:
	rm -f $(BINDIR)/latimer
	rm -rf $(LTDIR)

# ---- WebAssembly & zero-framework web workbench ----------------------------
#
# Stock LLVM clang targeting wasm32 and wasm-ld build latimer.wasm with no
# Emscripten. Where WASI_SYSROOT is given, wasm32-wasi is used; otherwise the
# freestanding shim in tools/wasm_libc.c and tools/wasm_inc/ links with zero
# host imports. Missing optional web tools never disturb default 'make'.

WASM_CC ?= $(shell for c in /opt/homebrew/opt/llvm/bin/clang /usr/local/opt/llvm/bin/clang clang-22 clang-21 clang-20 clang-19 clang-18 clang; do \
	command -v "$$c" >/dev/null 2>&1 || continue; \
	printf 'int f(void);\nint f(void){return 0;}\n' | "$$c" --target=wasm32-unknown-unknown -nostdlib -x c -c -o /dev/null - >/dev/null 2>&1 && { command -v "$$c"; break; }; \
done)

WASM_LD ?= $(shell for l in wasm-ld /opt/homebrew/opt/llvm/bin/wasm-ld /opt/homebrew/opt/lld/bin/wasm-ld /opt/homebrew/opt/lld@22/bin/wasm-ld /opt/homebrew/opt/lld@20/bin/wasm-ld /usr/local/opt/llvm/bin/wasm-ld /usr/local/opt/lld/bin/wasm-ld wasm-ld-22 wasm-ld-21 wasm-ld-20 wasm-ld-19 wasm-ld-18; do \
	command -v "$$l" >/dev/null 2>&1 && { command -v "$$l"; break; }; \
done)

WASI_SYSROOT ?=
TSC          ?= $(shell command -v tsc 2>/dev/null)
NODE         ?= $(shell command -v node 2>/dev/null)
PYTHON3      ?= $(shell command -v python3 2>/dev/null)
WEB_PORT     ?= 8080
WASM_DBG     ?=

WASM_WARN := -Wall -Wextra -pedantic -Werror -Wshadow -Wstrict-prototypes \
             -Wmissing-prototypes -Wformat=2 -Wundef -Wcast-align \
             -Wnull-dereference -Wconversion -Wold-style-definition \
             -Wdouble-promotion -Wswitch-enum -Wredundant-decls -Wwrite-strings

ifneq ($(WASI_SYSROOT),)
  WASM_TARGET  := wasm32-wasi
  WASM_SYSFLG  := --sysroot=$(WASI_SYSROOT)
  WASM_LIBCOBJ :=
else
  WASM_TARGET  := wasm32-unknown-unknown
  WASM_SYSFLG  := -nostdlib -ffreestanding -isystem tools/wasm_inc
  WASM_LIBCOBJ := obj/wasm/tools/wasm_libc.o
endif

WASM_CSRC := $(shell find src/core src/elf src/fe src/as src/ir src/xlat src/be src/emu src/why src/obs src/dbg src/mm tables -name '*.c' 2>/dev/null) \
             src/dev/api/lt_fat.c src/dev/api/lt_lz4.c src/dev/api/lt_zstd.c src/dev/ioc/lt_kshm.c
WASM_OBJ  := $(patsubst %,obj/wasm/%.o,$(basename $(WASM_CSRC))) obj/wasm/tools/ltwasm.o $(WASM_LIBCOBJ)
WASM_DEP  := $(WASM_OBJ:.o=.d)
DEP       += $(WASM_DEP)

WASM_CFLAGS  := -std=c99 -O2 $(WASM_WARN) --target=$(WASM_TARGET) $(WASM_SYSFLG) -Iinclude -Itables -MMD -MP
WASM_LDFLAGS := --no-entry --export-dynamic -z stack-size=1048576 \
                --initial-memory=83886080 --max-memory=134217728 \
                $(if $(WASM_DBG),,--strip-debug)

obj/wasm/%.o: %.c
	@mkdir -p $(dir $@)
	$(WASM_CC) $(WASM_CFLAGS) -c -o $@ $<

ifeq ($(or $(and $(WASM_CC),$(WASM_LD)),),)
wasm:
	@echo "wasm: needs clang with wasm32 support (WASM_CC) and wasm-ld (WASM_LD) on PATH." >&2; false
else
wasm: web/dist/latimer.wasm

web/dist/latimer.wasm: $(WASM_OBJ)
	@mkdir -p $(dir $@)
	$(WASM_LD) $(WASM_LDFLAGS) $(WASM_OBJ) -o $@
endif

ifeq ($(PYTHON3),)
web-samples:
	@echo "web-samples: needs python3 (PYTHON3) on PATH to stage sample kernels." >&2; false
else
web-samples:
	@mkdir -p web/dist/samples
	$(PYTHON3) tools/mksamp.py web/dist/samples
endif

ifeq ($(TSC),)
web-ts:
	@echo "web-ts: needs TypeScript compiler tsc (TSC) on PATH." >&2; false
else
web-ts:
	@mkdir -p web/dist
	$(TSC) --project web/tsconfig.json
	@printf '{\n  "type": "module"\n}\n' > web/dist/package.json
endif

web: wasm web-samples web-ts
	@mkdir -p web/dist/styles web/dist/assets
	cp web/index.html web/dist/index.html
	cp web/styles/*.css web/dist/styles/
	cp assets/latimer-logo.png web/dist/assets/latimer-logo.png

ifeq ($(or $(and $(TSC),$(NODE)),),)
web-check:
	@echo "web-check: needs tsc (TSC) and node (NODE) on PATH." >&2; false
web-test:
	@echo "web-test: needs tsc (TSC) and node (NODE) on PATH." >&2; false
else
web-check:
	$(TSC) --project web/tsconfig.json --noEmit
	$(NODE) tools/webchk.mjs

web-test: web web-check
	$(NODE) tools/webtest.mjs
endif

ifeq ($(NODE),)
web-serve:
	@echo "web-serve: needs node (NODE) on PATH to serve web/dist on port $(WEB_PORT)." >&2; false
else
web-serve: web
	$(NODE) tools/webserv.mjs $(WEB_PORT) web/dist
endif

$(TRUNNER): $(TOBJ) $(LOBJ) $(AOBJ)
	$(CC) $(CFLAGS) -Itests -Itests/fuzz $(LDFLAGS) -o $@ $^ $(LDLIBS) $(THRLIBS)

fuzz: $(FUZZER)

$(FUZZER): $(FOBJ) $(LOBJ)
	$(CC) $(CFLAGS) -Itests -Itests/fuzz $(LDFLAGS) -o $@ $^ $(LDLIBS)

lobj:
	@echo $(LOBJ)

test: $(TRUNNER)
	@sh tests/layers.sh
	@sh tests/rules.sh
	./$(TRUNNER)

gst: $(TRUNNER)
	./$(TRUNNER) --fam gst

layers:
	@sh tests/layers.sh

sources:
	@sh tests/sources.sh

cites:
	@sh tests/cites.sh

regen:
	@sh tests/regen.sh $(GEN)

benchmark:
	@LT_CFLAGS="$(CFLAGS)" CC="$(CC)" sh tests/benchmark.sh $(BENCH)

optchk:
	@LT_CFLAGS="$(CFLAGS)" CC="$(CC)" sh tests/optchk.sh $(OPT)

rules:
	@sh tests/rules.sh

tcover:
	@sh tests/tcover.sh

spvdif:
	@sh tests/assay/spvd.sh

gas:
	@sh tests/assay/gas.sh

assay:
	@sh tests/assay/gcn.sh
	@sh tests/assay/gas.sh
	@sh tests/assay/x86.sh
	@sh tests/assay/x86e.sh
	@sh tests/assay/a64.sh
	@sh tests/assay/rv.sh
	@sh tests/assay/spv.sh
	@sh tests/assay/amd.sh
	@sh tests/assay/vk.sh
	@sh tests/assay/spvf.sh
	@sh tests/assay/ttx.sh
	@sh tests/assay/nv.sh

help:
	@echo "Latimer builds with a C compiler and NASM. tables/ is checked in, so"
	@echo "OCaml is needed only when a spec changes."
	@echo
	@echo "  make              the library objects, latimer, the tools its words call and the shims"
	@echo "  make install      latimer onto your PATH, under PREFIX, default /usr/local"
	@echo "  make uninstall    take it off again"
	@echo "  make ltrun        run one kernel on the detected host, a card if present else here"
	@echo "  make latimer      the launcher and the shim, for running a whole program"
	@echo "  make shim         the CUDA driver shim alone, nvcuda.dll or libcuda.so.1"
	@echo "  make crtshim      the CUDA runtime shim alone, cudart64_12.dll or libcudart.so.12"
	@echo "  make cblshim      the cuBLAS shim alone, cublas64_12.dll or libcublas.so.12"
	@echo "  make hsashim      the HSA runtime shim alone, hsa-runtime64.dll or libhsa-runtime64.so"
	@echo "  make passing      libpassing.so, which is Palare, see docs/PALARE.md"
	@echo "  make ltdemo       a CUDA program that owns none of Latimer"
	@echo "  make ltvmm        the same asking through the driver allocator"
	@echo "  make ltcrt        the same through the CUDA runtime API"
	@echo "  make crtprb       put questions to the installed CUDA runtime"
	@echo "  make fatprb       decompress every fatbin in a DLL and lower it"
	@echo "  make fatx         write out the cubin each fatbin in a DLL carries"
	@echo "  make quick        the README quickstart, run rather than described"
	@echo "  make check        the doctor: detect the machine and run one kernel on each host"
	@echo "  make doctor       the same as make check"
	@echo "  make run RUN=k    run one kernel on the best host, LT_HOST=cpu|nv|amd overrides"
	@echo
	@echo "Checking it"
	@echo "  make test         every test, each in its own process"
	@echo "  make gst          the gst family alone, every guest on every host"
	@echo "  make assay        every encoding table against its assembler"
	@echo "  make gas          the AMDGCN assembler against itself and against llvm-mc"
	@echo "  make spvdif       generated blocks down the SPIR-V path against the reference interpreter"
	@echo "  make layers       who may name whom, run by make test"
	@echo "  make rules        the rules a script can check, run by make test"
	@echo "  make sources      every document the specs cite is where they say"
	@echo "  make cites        every hardware fact says where it was read"
	@echo "  make regen        every generated spec/ file is what its generator makes"
	@echo "  make optchk       every optimisation against the baseline, on its own"
	@echo "  make tcover       Tensix coverage against tt-llk"
	@echo "  make fuzz         the encoding-space fuzzer"
	@echo "  make litmus       build ltmm and run the litmus tests"
	@echo "  make clean        remove obj/ and what the build left in the root"
	@echo
	@echo "Measuring it, over a corpus under obj/ that a clean clone has not got"
	@echo "  make scan         lower a pile and tally refusals, the guest read from each file"
	@echo "  make gcover       scan the AMDGCN pile under obj/"
	@echo "  make pcover       scan the PTX pile under obj/"
	@echo "  make tscover      scan the Tensix pile under obj/"
	@echo "  make ltx          translate a pile of kernels four ways through the store"
	@echo "  make xstat        bytes and frame traffic per block"
	@echo "  make ltblas       the substituted BLAS against the reference"
	@echo "  make benchmark    how long translation and execution take, and the spread"
	@echo "  make benchmark BENCH=-g   the same on the cards, against the original"
	@echo "  make ltmm         the litmus tests against the memory model"
	@echo "  make ltrace       run a kernel and print every event it produced"
	@echo "  make ltdbg        walk a kernel one operation at a time"
	@echo "  make ltas         the SASS assembler on the command line"
	@echo "  make ltapi        which runtime entry points a program asks for, and whether Latimer has one"
	@echo "  make ltz          a cubin in, HLASM out"
	@echo "  make lobj         print the library object list"
	@echo
	@echo "Needing hardware or another toolchain"
	@echo "  make ltrt         emit SASS for a cubin, run both on an NVIDIA card"
	@echo "  make nvdump       run one cubin on the card, keep what it wrote"
	@echo "  make xdump        the same on the x86 host, for diffing against it"
	@echo "  make agree        diff two piles of dumps"
	@echo "  make hwrun        put a cubin on the card, optionally patched, and read the answer"
	@echo "  make mlrun        the same across many lanes, each lane read back on its own"
	@echo "  make amdrt        run a translated cubin on an AMD card, needs ROCm"
	@echo "  make rocr         ROCm's own hsa-runtime64 against Palare, one step at a time, needs ROCm"
	@echo "  make rocrun       run rocr under libpassing.so on tri_vadd_942.hsaco"
	@echo "  make zrun         a cubin to HLASM, assembled and run under z390"
	@echo "  make zexec        asm/z/exec/ltzexec.mlc assembled and run under z390"
	@echo "  make zbits        the same for ltzbits.mlc"
	@echo "  make zwave        the same for ltzwave.mlc"
	@echo "  make mkcub        PTX to cubin, through the driver already installed"
	@echo "  make nvx          put the questions in pythia/spec/probe.spec to the driver"
	@echo "  make nvo          the same over pythia/spec/oprobe.spec with typed probes, needs Booth and OCaml"
	@echo "  make nvsift       sweep the opcode field for instructions nobody names, SIFT= for arguments"
	@echo "  make sprobe       run one hand written SASS file on the card"
	@echo "  make sdump        say what the kernels in a cubin actually contain"
	@echo "  make nvload       hand a cubin to the driver loader without launching it"
	@echo "  make nvfire       run one candidate instruction in a process that expects to be killed"
	@echo "  make nvpack       put a kernel in a cubin of our own"
	@echo "  make vmprobe      ask the driver what its allocator calls things"
	@echo "  make corpus       build the kernels spec/sass/corpus.spec asks for"
	@echo "  make gcorpus      rebuild the AMD corpus wherever clang is around"
	@echo "  make pcorpus      build the PTX corpus spec/ptx/corpus.spec asks for"
	@echo "  make tcorpus      build the Tensix corpus spec/ttx/corpus.spec asks for"
	@echo "  make blas         the BLAS kernels under blas/ocaml to PTX, needs Booth"
	@echo
	@echo "Regenerating, needs ocamlopt or opam"
	@echo "  make gen          tables/ from spec/"
	@echo "  make herd         what the memory model allows"
	@echo
	@echo "In the browser, needs clang with wasm32, wasm-ld, tsc and node"
	@echo "  make wasm         compile the translator and Lingua VM to web/dist/latimer.wasm"
	@echo "  make web          stage samples, compile TypeScript and assemble web/dist/"
	@echo "  make web-check    typecheck, zero-any, 100% TSDoc and WCAG contrast audit"
	@echo "  make web-test     run every Wasm and UI test under 100% coverage"
	@echo "  make web-serve    serve web/dist/ locally on 127.0.0.1:\$$(WEB_PORT)"
	@echo
	@echo "Environment"
	@echo "  PREFIX, DESTDIR   where make install puts latimer, default /usr/local"
	@echo "  LATIMER_ROOT      the checkout latimer should take the shim from"
	@echo "  LT_DOCS           where the document shelf is, for make sources"
	@echo "  GEN               which generators make regen runs, default all of them"
	@echo "  BENCH             arguments for make benchmark, -r N, -c other/ltbench, -g"
	@echo "  OPT               which optimisations make optchk runs, default all of them"
	@echo "  LT_CUDART         the installed cudart64_12.dll, for crtprb and mkent"
	@echo "  LT_GGML           the installed ggml-cuda.dll, for crtprb and fatx"
	@echo "  LT_OPT            which optimisations to turn on. latimer env prints them"
	@echo "                    and every other switch, from spec/cfg/flags.spec"
	@echo "  Z390, BOOTH       where z390 and Booth are, for the targets that need them"
	@echo "  WASM_CC, WASM_LD  the wasm32 clang and wasm-ld, found automatically if around"
	@echo "  WASI_SYSROOT      an optional WASI sysroot; freestanding libc is used without"
	@echo "  TSC, WEB_PORT     the TypeScript compiler and the port make web-serve listens on"
	@echo
	@echo "tools/ holds the rest, each doing one thing. They are built by the"
	@echo "target of the same name and none of them is the front door."

quick: ltrun$(EXE) ltdemo$(EXE) $(TARGET) $(SHIM)
	@sh tests/quick.sh

clean:
	rm -rf obj web/dist $(TARGET) $(TRUNNER) $(FUZZER) $(SHIM) $(HSASHIM) $(CRTSHIM) $(CBLSHIM) xstat$(EXE) ltcrt$(EXE) crtprb$(EXE) fatprb$(EXE) fatx$(EXE) ltvmm$(EXE) vmprobe$(EXE)

-include $(DEP)
