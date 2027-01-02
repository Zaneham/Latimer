# Why a translation stopped. The number cannot change and must always be stable.

isa     why
format  codes
source  latimer

code 1   notelf    the file is not an ELF64 image
code 2   badtype   the object type is not REL, EXEC or DYN
code 3   badmach   e_machine names no guest this build knows
code 4   sectrunc  a section lies outside the file
code 5   symtrunc  the symbol table lies outside the file
code 6   toosect   the image has more sections than the table holds
code 7   toosym    the image has more symbols than the table holds
code 8   nokern    no kernel of that name is in the image
code 9   nokdesc   the kernel descriptor is missing or the wrong size
code 10  badbody   the kernel body is empty or not whole instructions
code 11  cbsmall   the constant bank is smaller than the parameter base
code 12  badisa    the image is not for this front end
code 13  noprm     the image says nothing about the kernel's parameters
code 14  badprm    the parameter metadata does not parse
code 15  prmfull   the kernel has more parameters than the block holds
code 16  prmover   a parameter lies outside the parameter block
code 17  prmkind   the metadata names a parameter kind this build does not know
code 18  prmhide   the parameter is one the runtime supplies and no harness can
code 19  reltrunc  a relocation section lies outside the file or names no target

code 20  blkfull   the block holds no more instructions
code 21  valfull   the block holds no more values
code 22  lblfull   the block holds no more labels
code 23  lblopen   a label was named and never placed
code 24  badarity  the operation was given the wrong number of operands
code 25  toorel    the image has more relocations than the table holds
code 26  opsfull   the instruction has more operands than one element holds
code 27  fnfull    the module declares more functions than the table holds
code 28  subscope  the body opens a nested scope and this front end lowers one flat body
code 29  devprint  device-side printf is a ring buffer in device memory the host drains after a launch, and nothing here drains one
code 30  callflat  the call enters another function's body and this front end lowers one flat body
code 31  calllive  the call's result is read by code that follows, so passing over the call would leave a value nothing wrote
code 32  callargs  the call's operands do not match the parameters the callee declares

code 40  nodecode  no instruction claims that encoding
code 41  badtgt    the target is not one this front end knows
code 42  badfield  a field lies outside the instruction
code 43  badlen    the instruction runs past the end of the code
code 44  badsyn    the source does not parse
code 45  nomnem    nothing in the table is an instruction of that name
code 46  fldwide   the value does not fit the bits the field has
code 47  nofield   the instruction has no field of that name
code 48  noctl     the line does not state its scheduling control
code 49  litrange  the integer literal is larger than the value it has to fit

code 60  norule    no lowering rule matches
code 61  fieldval  a field holds a value no rule covers
code 62  nosreg    no special register is mapped to that index
code 63  noslot    an operand resolved to nothing
code 64  noreg     the register is one the lowering cannot name
code 65  badexec   an exec push and pop do not pair
code 66  cbrange   the constant bank read is outside the parameter block
code 67  cbbank    the constant bank is not the one holding parameters
code 68  wide128   the access is wider than a register pair
code 69  badbr     a branch leaves the kernel
code 70  nomod     a modifier is set that no rule consumes
code 71  nolane    the launch state cannot be seeded
code 72  nosource  no permitted source settles what this instruction does
code 73  badusgpr  the declared user SGPR count is below the registers it enables
code 74  shfclamp  the shift clamps its count and only the wrapping form is lowered
code 75  toolong   the rule the instruction needs is longer than a rule can be
code 76  nostate   the device state the address needs was never seen
code 77  dstfmt    no conversion is written down for that destination format
code 78  indcall   the call reads its target from a register
code 79  nocallee  nothing in the image says which function the call goes to
code 80  recurse   the call graph comes back to a function already on the way in
code 81  toofunc   the kernel reaches more functions than the walk holds
code 82  noimage   the code arrived without the image its relocations live in
code 83  strayret  a return sits in a function nothing calls
code 84  noreloc   an immediate is relocated by something no rule reads
code 85  toosite   the function is called from more sites than the return holds
code 86  noname    the value comes from state the IR has no name for
code 87  tooelem   the source holds more elements than one kernel walk allows
code 88  nomacro   the instruction runs a macro whose body is device state nothing models
code 89  maskgap   the saved mask says nothing about the lanes that were off
code 90  vecopnd   the operand is a vector and each element needs its own access
code 91  nomatrix  the instruction multiplies matrices across the wave and the IR has no operation that says so
code 92  dpplane   the source is read out of another lane by a control no rule reads
code 93  subdword  the operand is part of a register and no rule reads a register that way
code 94  packhalf  the operation works on two halves of a register and no rule splits them
code 95  noaddr    the declaration cannot be given an address in its space
code 96  notrap    the trap handler and whether traps are taken at all are outside the image
code 97  dppbnd    the control leaves a lane with no source and the instruction is not a move it can keep
code 98  dppmask   the row or bank mask writes part of the wave and the destination is not a mask
code 99  dppfetch  fetch-inactive reads a lane the exec mask has turned off


code 100 noop      the host has no encoding for that operation
code 101 notype    the host has no encoding for that type
code 102 nocmp     the host has no encoding for that comparison mode
code 103 codefull  the emitted code is larger than the buffer
code 104 fixfull   the host holds no more fixups
code 105 toobar    the block has more barriers than the host runs
code 106 toolane   the launch asks for more lanes than the host runs
code 107 dblrnd    the host would have to round twice and the answers differ
code 108 nohreg    the host has no register left to hold the value
code 109 execbal   the block leaves the host's exec stack unbalanced
code 110 nornd     the host cannot reach that rounding mode
code 111 nowave    the host reaches no lane but the one it is running
code 112 nowidth   the block never said how wide its wave is
code 113 badwidth  the host cannot run a wave of that width
code 114 lanediv   a cross-lane operation sits where a branch can skip it
code 115 nofold    the fold does not split into the widths the host reduces
code 116 nosel     the host's byte selector is not the table the IR names
code 117 nocall    the host's ret ends the lane, so a call cannot come back
code 118 nojoin    the host finds no one place to set the barrier the lanes rejoin on
code 119 toojoin   more divergent regions are open at once than the warp has barriers
code 120 toobb     the block has more basic blocks than the host's join analysis holds
code 121 noscope   the host cannot reach that memory scope
code 122 noord     the host cannot reach that memory ordering
code 123 trapped   the kernel ran a trap and the launch stopped where it stood
code 124 matexec   a matrix product forces every lane on and the wave is narrowed here
code 125 matmod    the matrix instruction broadcasts or swizzles its blocks
code 126 matwave   the shape wants a wave the block does not have
code 127 execfull more exec masks are live at once than the lowering holds
code 128 numsnan   the wave settles a signalling NaN the 754-2019 way and the IR has the 2008 rule
code 129 madround  the multiply-add rounds once or twice and no document on this desk says which
code 130 numprop   the minimum propagates a NaN and orders the noughts and the IR has neither
code 131 turnarg   the operand is a turn and the sine takes radians, and no rule writes the constant between
code 132 divhelp   the divide helper writes two results or reads the exponent, and the IR has neither shape
code 133 novkdev   no Vulkan device here answers to the name LT_VKDEV gives
code 134 noperm    the immediate names no lane permutation the IR declares
code 135 nostop    the emitted kernel has no way to tell its caller a wave stopped
code 136 matlay    the target's matrix unit does not hold a fragment the way the block's shape says
code 137 matacc    the matrix accumulates into half a register an element and the IR's accumulator is a whole one
code 138 mattype   the matrix multiplies at a width the IR has no type for
code 139 nolaneop  the device offers no cross-lane operation of the kind the module needs

code 140 nomodule  no module of that name is loaded
code 141 nofunc    no function of that name is in the module
code 142 noargs    the launch passed more arguments than the block holds
code 143 noentry   nothing in this runtime stands behind that entry point

code 144 nohostx   the machine this is running on has not got the instruction set extension the emitted code needs
code 145 evexform  no EVEX prefix states that tuple type at that vector length, or that broadcast on that tuple
code 146 tooidx    the block has more instructions or values than the host indexes
code 147 matfrag   the fragment's row comes from the lane number and the descriptor has no digit for it
code 148 selnib    the permute selector arrives in a register and its nibbles are not the IR's byte table
code 149 mati8     the host does not emit an int8 matrix instruction yet

code 150 nosubst   no substitute kernel stands behind that BLAS call
code 151 badincx   the substitute BLAS runs unit stride only and the call asks for another
code 152 badtran   the call names a transpose mode the substitute BLAS does not know
code 153 badgemm   the GEMM shape needs an index or a batch wider than the kernel forms

code 154 matf16    the host does not emit an f16-accumulate matrix instruction yet
code 155 barbal    the host placed a different number of barriers than it counted in the block

code 156 badxtyp   the Ex call names a data type or a compute type the substitute BLAS does not run
code 157 badside   the solve names a side, fill mode or diagonal the substitute BLAS does not know
code 158 badtrsm   the triangular solve needs an index or a batch wider than the kernel forms

code 170 xnoguest  no front end in this build translates that guest
code 171 xtoobig   the translation is larger than the whole arena
code 172 xbadfile  a stored translation is truncated, malformed or fails its checksum
code 173 xbadver   a stored translation was written by another store format
code 174 xdrift    a stored translation does not match the one a fresh translate makes
code 175 xnowrite  the store directory would not take the translation
code 176 xnoadm    nothing has said the host can emit this block, so it is not one to dispatch

code 200 knofd     the call arrived on a descriptor this device never opened
code 201 kbadreq   the request number belongs to no KFD ioctl this build knows
code 202 kbadarg   the request encodes a size or direction the table does not agree with
code 203 knoioc    the ioctl is one this device does not answer
code 204 kbadgpu   the call names a device this model does not have
code 205 knova     the allocation named no virtual address and the device chooses none
code 206 kvarange  the range wraps, is empty, or is larger than the address space holds
code 207 kvaclash  the range overlaps one already allocated
code 208 kbofull   the device holds no more buffer objects
code 209 knobo     no buffer object carries that handle
code 210 kqfull    the device holds no more queues
code 211 knoq      no queue carries that identifier
code 212 kqtype    the queue type is not one the command processor runs
code 213 kringsz   the ring size is not a whole power-of-two number of packets
code 214 kringva   the ring, the read pointer or the write pointer is not in mapped memory
code 215 kevfull   the device holds no more events
code 216 knoev     no event carries that identifier
code 217 kevtype   the event type is not one this device raises
code 218 knorun    the runtime was never enabled
code 219 kvmtwice  the address space was acquired already
code 220 knovm     no address space was acquired
code 221 kpkttype  the packet type is not one the command processor runs
code 222 kpktrsv   a reserved field of the packet is not zero
code 223 kwrap     the write index runs further ahead of the read index than the ring holds
code 224 knokd     the dispatch names an address no kernel was translated at
code 225 knoelf    the executable mapping does not begin with an ELF header
code 226 kkofull   the device holds no more code objects
code 227 kkrnfull  the code object holds more kernels than the device translates
code 228 kkargs    the kernel argument block is not in mapped memory
code 229 kgrid     the grid or the workgroup is empty, ragged, or wider than the host runs
code 230 knosig    the completion signal is not an address the device may write
code 231 kdbell    the doorbell is not one this device handed out
code 232 kmmapoff  the mmap offset names nothing the device handed out
code 233 kqdead    the queue is in error and takes no more packets
code 234 knotopo   the node property the runtime asked for was never sourced
code 235 kusgpr    the kernel wants a user SGPR no ioctl ever gave the device a value for
code 236 kbarwait  a barrier packet depends on a signal nothing has satisfied
code 237 kbadkd    the kernel descriptor names an entry outside executable mapped memory
code 238 kextent   no exit closes the code reachable from the entry before the mapping ends
code 239 kdevfull  the model holds no more devices
code 240 kvenfmt   the vendor packet's format is not one the command processor runs
code 241 kibva     the indirect buffer is empty, longer than the device walks, or not in mapped memory
code 242 kpm4op    the PM4 opcode is not one an AQL queue's command processor runs
code 243 kpm4len   a PM4 packet runs past the end of its indirect buffer
code 244 knoset    no device set was stated, so the model has nothing to present

code 250 rnoasic  the ASIC is not one this build models
code 251 rnoblk   the register offset falls in no block of this ASIC
code 252 rnoreg   the block has no register at that offset
code 253 rwall    the register is one the block does not model, and the refusal names the file that would
code 254 rblkver  the block version is not one this build models
code 255 rnopa    the physical address is in no memory the device owns
code 256 rwalk    the page walk found no valid entry for the address
code 257 rvmctx   the address space has no page table root
code 258 rtf      the page directory asks to translate further, which is not modelled
code 259 rdbell   the doorbell index names no queue the command processor was given
code 260 rqfull   the command processor holds no more hardware queues
code 261 rmqd     the queue descriptor is not in memory the device can read
code 262 rring    the ring is not in memory the device can read
code 263 rpm4op   the PM4 opcode is not one the command processor runs
code 264 rpm4len  the packet runs past the end of what was submitted
code 265 rpm4arg  the packet names a destination or an engine the command processor does not have
code 266 rwait    a wait on a register or memory cannot be satisfied and would hang
code 267 rib      the indirect buffer is not in memory the device can read or nests too deep
code 268 rmesop   the MES opcode is not one the scheduler runs
code 269 rmesmisc the MES misc opcode is not one the scheduler runs
code 270 rmesq    the MES queue type is not one the scheduler runs
code 271 rmesrsc  the scheduler was handed a queue before its resources were set
code 272 rvmid    no VMID is free for the process the scheduler was handed
code 273 rih      the interrupt ring is not enabled or has overflowed
code 274 rdisc    the discovery table does not fit the space the driver reads it from
code 275 rkoscan  no code object begins in the pages behind the kernel descriptor
code 276 rqdead   the hardware queue is in error and takes no more doorbells
code 277 rfence   the fence address is not in memory the device can write
code 278 rident   the process address space is not identity mapped, and the host runs kernels on guest addresses
code 279 rdbrng   the doorbell index is outside the range the engine was given

code 280 vsmall   the buffer offered will not hold the image the driver has to be given
code 281 vnoscrt  nothing states the register address the BIOS scratch registers start at
code 282 vnorev   nothing states the revision this table ships at, so the image does not carry it
code 283 vnostr   the image needs a string the caller did not give, and the driver reads past the end without it
code 284 toothrd  the placement maps two threads and the test has more

code 285 wavequit a lane leaves the wave where a cross-lane operation still waits for it

code 290 pnoinit  the PCI function was never brought up
code 291 pcfgoff  the configuration access lies outside the space this function answers
code 292 pcfgw    the configuration access is not one, two or four bytes on its own boundary
code 293 pnodec   memory decoding is off, so the function claims no address
code 294 pnobar   the address falls in no aperture this function claims
code 295 pbarsz   the access runs past the end of the aperture it starts in
code 296 pnomstr  bus mastering is off, so the function may not write host memory
code 297 pnointx  an interrupt was raised with MSI-X disabled, and this function presents no INTx pin
code 298 pmsixad  the address MSI-X was programmed with is in no memory the device may reach
code 299 prebarsz the size asked of the resizable BAR is not one the capability offers

code 300 tnopart  the part named is not one this build presents a PCI Express tile for
code 301 ttlbwin  the offset lies in no configurable window this part's aperture has
code 302 tnonoc   the window resolves to a NoC address and the NoC behind it was never brought up
code 303 tnoirq   no document on this disk states this function's interrupt capability
code 304 tbar2w   the control aperture takes aligned 32-bit accesses and this one is neither
code 305 tnoctl   the control aperture offset is controller state no document on this disk lays out
code 306 tstate   the buffer offered will not hold the configuration a link reset has to restore

code 310 nnoup    the NoC was never brought up, so no tile answers
code 311 nnopart  the part named is not one this build carries a NoC grid for
code 312 nnotile  the coordinate lies outside the grid this part has
code 313 nnoaddr  the address is not one that kind of tile answers
code 314 nnoniu   the address is in the tile's NIU register block, which this level does not model
code 315 nnobak   no memory is attached behind that address in that tile
code 316 nnolen   the length is not one the NoC carries to that kind of address
code 317 nnoalgn  the address does not meet the alignment that request asks of it
code 318 nnotype  the request type is not one this part carries
code 319 nnobcst  a read asked to broadcast, or the rectangle reaches no tile that receives one
code 320 nnoroom  the array offered will not hold the path or the destinations
code 321 nnoatom  the atomic operations are documented and this level does not carry them

code 330 fnomag   the image does not begin with the fatbin magic
code 331 fhdrsz   the fatbin header is shorter than the fields it carries
code 332 fentoff  an entry lies outside the fatbin
code 333 fkind    the entry is neither PTX nor cubin
code 334 fzstd    the payload is a zstd frame and this build has no decoder
code 335 fnoent   no entry in the fatbin is one this build can load
code 336 fbig     the fatbin is larger than the register holds
code 337 cnostub  the launch names a host stub no registration bound
code 338 cfull    the registration table holds no more entries
code 339 cgraph   graph capture and replay is not built
code 340 cnocfg   no call configuration is pushed for this launch
code 341 cnopeer  the device has no peer, so peer access cannot be enabled

code 350 zmag     the payload does not begin with the zstd frame magic
code 351 ztrunc   the compressed payload ends inside a field it declared
code 352 zcorr    the compressed payload does not decode to what it says it does
code 353 zroom    the buffer offered will not hold what the payload decompresses to
code 354 zbig     the payload asks for a table wider than the format allows
code 355 zdict    the frame names a dictionary and none was registered
code 356 fcomp    the entry is compressed in a scheme this build has no decoder for
code 357 fdsize   the entry decompressed to a length its header did not state

code 358 toonm    the name is longer than the buffer that has to hold it
code 359 strtab   the string table does not end in a null byte
code 360 lnocard  no driver and no card is here, so nothing can back a device with one
code 361 lcardup  the driver refused to bring the card up or does not address host and device alike
code 362 lcardfl  the slab the card shares with this process has no room left
code 363 lcardld  the driver refused the image or found no entry of that name in it
code 364 lcardrn  the driver refused the launch
code 365 lnoeng   the device names a backing engine this build does not carry
code 366 lxdev    the address belongs to no buffer of the device it was handed to
code 367 lxsize   the copy runs past the end of the buffer it starts in
code 368 lnoargs  the launch carries fewer arguments than the kernel reads
code 369 lxdisp   the kernel reads the dispatch packet, which is not memory the backing card reaches
code 370 lnoroom  the device has lent out all the memory it owns
code 371 dkfull   the device heap has no room for another translated kernel
code 372 hnotgt   the agent set names a target this build carries no tables for
code 373 hxagent  the object was made on another agent, and agents share nothing
code 374 hxisa    the code object is not for the ISA the agent presents
code 375 hnowait  the wait names a condition nothing here can go on to satisfy
code 376 dmfull   the device heap has no room for another module's function table
code 377 vmoff    a mapping at an offset into an allocation needs address translation under it, and this device has none
code 378 vmtwice  the allocation is mapped at another address already, and one allocation cannot be in two places
code 379 ldsbig   the launch asks for more group memory than the target's LDS holds

code 380 noclock  this platform offers no monotonic clock, so nothing here can be timed
code 381 clkback  the monotonic clock read lower the second time than the first
code 382 clkgrn   the interval is shorter than the clock's own tick, so the figure would be the grain
code 383 nowork   there is nothing here to measure
code 384 fewreps  fewer repeats finished than a median and a spread need

code 385 nogpu    no card of that kind answered here, so nothing could be timed on it
code 386 gpuload  the device refused the image or found no entry of that name in it
code 387 gpurun   the device refused the launch, so the interval around it means nothing
code 388 gpuwobb  the same launch twice wrote different bytes, so the figure is not of one thing

code 390 optsyn   LT_OPT does not read as a level followed by names to add and take away
code 391 optname  LT_OPT names an optimisation this build does not carry
code 392 optlong  LT_OPT is longer than the buffer that has to hold it
code 393 varlong  the environment variable's value is longer than the buffer that has to hold it

code 394 lblkshp  the launch names a block or a grid with a dimension of nought, so there is no lane in it to run
code 395 lane1d   this host numbers a block's lanes along one dimension, and the block it was handed is not one-dimensional

code 400 hfault   the kernel faulted on the host, and the replay stopped the lane before the operation
code 401 cfault   the card reported an illegal memory access, and the host replay stopped the lane before the operation
code 402 cclean   the card reported an illegal memory access, and the same launch ran clean on the host

code 403 astop    a wave stopped at a trap, and the line it stopped on is the value

code 404 emread   read a register before its load returned
code 405 emwaw    wrote a register a load had not yet returned into
code 406 emooo    waited on an out-of-order counter for anything but zero
code 407 emfull   the kernel needs more than the emulator holds
code 408 emnorow  no wait counter for this memory instruction on this target
code 409 emstale  read memory another wave stored before a wait covered it
code 410 emwar    wrote a register a store was still reading
code 411 emfn     the kernel calls other functions, and the emulator follows one
code 412 emlate   read a two-cycle result one cycle early
code 413 emrace   read memory another thread wrote, with no barrier between
code 414 emwwr    two threads wrote the same memory with no barrier between
code 415 emwild   the emulator stopped a lane before an operation that reaches outside every region of the launch
code 416 pcdata   the code takes the address of something in its own object, and that part of the object is not here to point at
