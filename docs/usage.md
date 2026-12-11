# Using it

make quick                              run everything under Getting started for you
    make latimer ltrace ltdbg ltas scan     build the launcher and the tools its words call
    ./latimer doctor                        what this machine can use
    ./latimer list kernel.cubin             list the kernels in a file
    ./latimer run --host cpu kernel.cubin   run it on cpu, nv or amd
    ./latimer ./program                     run a whole program
    ./latimer -n ./program                  say what would happen, don't run it
    ./latimer trace kernel.ptx name         print everything that happened
    ./latimer debug kernel.ptx name         step through one operation at a time
    ./latimer scan kernel.cubin             lower it and tally what refused
    ./latimer asm -p kernel.cubin           every SASS instruction as source
    ./latimer env                           every setting you can change

Each word hands on to a tool that still works by itself: `ltrun`, `ltrace`, `ltdbg`, `scan` and `ltas`.

If a kernel crashes, Latimer replays it on the CPU and writes a dump saying exactly where and why. Yes this has saved me an unholy amount of time.
