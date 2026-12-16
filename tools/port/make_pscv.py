#!/usr/bin/env python3
"""make_pscv.py <user folder> <out.pscv>: packs a requester's images to build them into a custom .elf.

Same layout as patchRom/user/: covers/ (red, blue, yellow), minis/ (one .png per Pokemon by English name
or number, subfolders too, optional pikachu-yellow.png), battle_base/ (ball, ball_rival, ball_swap), iconball.png (in minis/ or battle_base/).
The result has the same format the game reads from the .3dsx and the .cia RomFS (PSCV)."""
import os, struct, sys

NAMES = "bulbasaur,ivysaur,venusaur,charmander,charmeleon,charizard,squirtle,wartortle,blastoise,caterpie,metapod,butterfree,weedle,kakuna,beedrill,pidgey,pidgeotto,pidgeot,rattata,raticate,spearow,fearow,ekans,arbok,pikachu,raichu,sandshrew,sandslash,nidoran-f,nidorina,nidoqueen,nidoran-m,nidorino,nidoking,clefairy,clefable,vulpix,ninetales,jigglypuff,wigglytuff,zubat,golbat,oddish,gloom,vileplume,paras,parasect,venonat,venomoth,diglett,dugtrio,meowth,persian,psyduck,golduck,mankey,primeape,growlithe,arcanine,poliwag,poliwhirl,poliwrath,abra,kadabra,alakazam,machop,machoke,machamp,bellsprout,weepinbell,victreebel,tentacool,tentacruel,geodude,graveler,golem,ponyta,rapidash,slowpoke,slowbro,magnemite,magneton,farfetchd,doduo,dodrio,seel,dewgong,grimer,muk,shellder,cloyster,gastly,haunter,gengar,onix,drowzee,hypno,krabby,kingler,voltorb,electrode,exeggcute,exeggutor,cubone,marowak,hitmonlee,hitmonchan,lickitung,koffing,weezing,rhyhorn,rhydon,chansey,tangela,kangaskhan,horsea,seadra,goldeen,seaking,staryu,starmie,mr-mime,scyther,jynx,electabuzz,magmar,pinsir,tauros,magikarp,gyarados,lapras,ditto,eevee,vaporeon,jolteon,flareon,porygon,omanyte,omastar,kabuto,kabutops,aerodactyl,snorlax,articuno,zapdos,moltres,dratini,dragonair,dragonite,mewtwo,mew".split(",")
IMG = (".png", ".jpg", ".jpeg", ".bmp")


def files(d, recursive=False):
    if not os.path.isdir(d):
        return []
    if not recursive:
        return sorted(os.path.join(d, f) for f in os.listdir(d) if os.path.isfile(os.path.join(d, f)))
    return sorted(os.path.join(r, f) for r, _, fs in os.walk(d) for f in fs)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    user, out = sys.argv[1], sys.argv[2]
    entries = []
    covers = files(os.path.join(user, "covers"))
    for es, en in (("rojo", "red"), ("azul", "blue"), ("amarillo", "yellow")):
        for f in covers:
            base, ext = os.path.splitext(os.path.basename(f))
            if base.lower() in (en, es) and ext.lower() in IMG:
                entries.append((es + ext.lower(), f)); break
    png = {}
    for f in files(os.path.join(user, "minis"), True):
        base, ext = os.path.splitext(os.path.basename(f))
        if ext.lower() == ".png":
            png.setdefault(base.lower(), f)
    minis = 0
    for i, n in enumerate(NAMES):
        num = i + 1
        for k in (n, str(num), "%03d" % num):
            if k in png:
                entries.append(("mini_%03d.png" % num, png[k])); minis += 1; break
    for k in ("pikachu-yellow", "152"):
        if k in png:
            entries.append(("mini_152.png", png[k])); break
    bases = files(os.path.join(user, "battle_base"))
    for k in ("ball", "ball_rival", "ball_swap"):
        for f in bases:
            if os.path.basename(f).lower() == k + ".png":
                entries.append((k + ".png", f)); break
    # la bola de la pantalla libre: iconball.png en minis/ o battle_base/, a 64x64 como agregar_portadas.ps1
    ib = png.get("iconball") or next((f for f in bases if os.path.basename(f).lower() == "iconball.png"), None)
    if ib:
        try:
            from PIL import Image
            import io
            im = Image.open(ib).convert("RGBA").resize((64, 64), Image.LANCZOS)
            buf = io.BytesIO(); im.save(buf, "PNG")
            entries.append(("iconball.png", buf.getvalue()))
        except ImportError:
            sys.exit("iconball.png needs Python Pillow to be resized (pip install pillow)")
    if not entries:
        sys.exit("No images found in " + user)
    if len(entries) > 255:
        sys.exit("Too many images (max 255)")
    pack = bytes([len(entries)])
    for name, f in entries:
        data = f if isinstance(f, bytes) else open(f, "rb").read()
        pack += bytes([len(name)]) + name.encode() + struct.pack("<I", len(data)) + data
    with open(out, "wb") as o:
        o.write(pack + struct.pack("<I", len(pack)) + b"PSCV")
    print("user pack: %d image(s), %d minis, %d KB -> %s" % (len(entries), minis, len(pack) // 1024, out))


if __name__ == "__main__":
    main()
