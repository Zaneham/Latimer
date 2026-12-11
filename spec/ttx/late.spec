# What a Tensix SFPU result is not ready for on the next cycle.

isa     ttx
format  ttxlate

late SFPADD                 in wormhole..
late SFPADDI                in wormhole..
late SFPMAD                 in wormhole..
late SFPMUL                 in wormhole..
late SFPMULI                in wormhole..
late SFPLUT                 in wormhole..
late SFPLUTFP32             in wormhole..
late SFPMUL24               in blackhole
late SFPSHFT2  mod 2 3 4    in wormhole

stall                       in blackhole

blind SFPAND   15 12 mod 1  in blackhole
blind SFPOR    15 12 mod 1  in blackhole
blind SFPIADD  7 4          in blackhole
