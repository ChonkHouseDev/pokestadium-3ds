#!/usr/bin/env python3
# minis.py: pone TUS imagenes en pokestadium.3dsx y pokestadium_diag.3dsx (los de esta carpeta). Solo usa Python 3.
#
#   py minis.py                  si en .\minis faltan minis, baja PokeSprite a esta PC y saca los que se usan;
#                                luego pega minis y etiquetas a los .3dsx
#   py minis.py --solo-pegar     no baja nada: pega lo que ya haya en .\minis y .\cartuchos
#   py minis.py --zip X.zip      usa un ZIP de PokeSprite que ya bajaste (Code > Download ZIP) en vez de bajarlo
#
# Que pega:
#   - Minis del tablero de batalla (.\minis): un PNG por Pokemon con su nombre en ingles (bulbasaur.png, mr-mime.png,
#     nidoran-f.png...) o su numero (25.png o 025.png). Tambien sirve una copia completa de PokeSprite ahi adentro.
#   - La base: ball.png. La del rival, si quieres otra: ball_rival.png. La de transicion (se ve mientras el Pokemon
#     no ha salido, se cambia o se debilito): ball_swap.png.
#   - El Pikachu de Yellow (el inicial, con su entrenador original): pikachu-yellow.png si lo pones tu; si no,
#     pikachu-starter.png o pikachu-original-cap.png. Sin ninguno sale el Pikachu normal.
#   - Etiquetas de los cartuchos (.\cartuchos): rojo, azul y amarillo en PNG, JPG o BMP.
# Despues manda el .3dsx como siempre (enviar_3ds.bat): al arrancar, el juego las ajusta y las guarda en la SD.
import argparse
import os
import re
import struct
import sys
import tempfile
import urllib.request
import zipfile

URL = 'https://github.com/msikma/pokesprite/archive/refs/heads/master.zip'
NOMBRES = ('bulbasaur,ivysaur,venusaur,charmander,charmeleon,charizard,squirtle,wartortle,blastoise,caterpie,metapod,'
           'butterfree,weedle,kakuna,beedrill,pidgey,pidgeotto,pidgeot,rattata,raticate,spearow,fearow,ekans,arbok,'
           'pikachu,raichu,sandshrew,sandslash,nidoran-f,nidorina,nidoqueen,nidoran-m,nidorino,nidoking,clefairy,'
           'clefable,vulpix,ninetales,jigglypuff,wigglytuff,zubat,golbat,oddish,gloom,vileplume,paras,parasect,'
           'venonat,venomoth,diglett,dugtrio,meowth,persian,psyduck,golduck,mankey,primeape,growlithe,arcanine,'
           'poliwag,poliwhirl,poliwrath,abra,kadabra,alakazam,machop,machoke,machamp,bellsprout,weepinbell,'
           'victreebel,tentacool,tentacruel,geodude,graveler,golem,ponyta,rapidash,slowpoke,slowbro,magnemite,'
           'magneton,farfetchd,doduo,dodrio,seel,dewgong,grimer,muk,shellder,cloyster,gastly,haunter,gengar,onix,'
           'drowzee,hypno,krabby,kingler,voltorb,electrode,exeggcute,exeggutor,cubone,marowak,hitmonlee,hitmonchan,'
           'lickitung,koffing,weezing,rhyhorn,rhydon,chansey,tangela,kangaskhan,horsea,seadra,goldeen,seaking,staryu,'
           'starmie,mr-mime,scyther,jynx,electabuzz,magmar,pinsir,tauros,magikarp,gyarados,lapras,ditto,eevee,'
           'vaporeon,jolteon,flareon,porygon,omanyte,omastar,kabuto,kabutops,aerodactyl,snorlax,articuno,zapdos,'
           'moltres,dratini,dragonair,dragonite,mewtwo,mew').split(',')
PIKACHU_YELLOW = ('pikachu-yellow', 'pikachu-amarillo', 'pikachu-starter', 'pikachu-original-cap')
BASE = ('ball', 'pokeball', 'poke')
BASE_RIVAL = ('ball_rival', 'ball-rival')
BASE_SWAP = ('ball_swap', 'ball-swap', 'ball_cambio', 'ball-cambio')
AQUI = os.path.dirname(os.path.abspath(__file__))


def buscar_png(minis):
    """nombre (sin .png, en minusculas) -> ruta. Mandan los sueltos en .\\minis y los de pokemon-gen8\\regular."""
    png = {}
    if not os.path.isdir(minis):
        return png
    raiz = os.path.normcase(os.path.abspath(minis))
    for carpeta, _, archivos in os.walk(minis):
        partes = os.path.normcase(os.path.abspath(carpeta)).replace('\\', '/').split('/')
        if 'shiny' in partes or 'female' in partes or 'right' in partes:
            continue
        ruta = '/'.join(partes)
        bueno = (os.path.normcase(os.path.abspath(carpeta)) == raiz or ruta.endswith('pokemon-gen8/regular')
                 or ruta.endswith('items/ball'))
        for a in archivos:
            if a.lower().endswith('.png'):
                k = a[:-4].lower()
                if k not in png or bueno:
                    png[k] = os.path.join(carpeta, a)
    return png


def minis_de(png):
    """lista de (nombre dentro del .3dsx, ruta) y cuantos de los 151 hay"""
    entradas, cuantos = [], 0
    for i, nombre in enumerate(NOMBRES):
        num = i + 1
        for k in (nombre, str(num), '%03d' % num):
            if k in png:
                entradas.append(('mini_%03d.png' % num, png[k]))
                cuantos += 1
                break
    for k in PIKACHU_YELLOW:
        if k in png:
            entradas.append(('mini_152.png', png[k]))
            print('  Pikachu de Yellow: ' + png[k])
            break
    for claves, nombre, que in ((BASE, 'ball.png', 'base'), (BASE_RIVAL, 'ball_rival.png', 'base del rival'),
                                (BASE_SWAP, 'ball_swap.png', 'base de transicion')):
        for k in claves:
            if k in png:
                entradas.append((nombre, png[k]))
                print('  %s: %s' % (que, png[k]))
                break
    return entradas, cuantos


def sacar_del_zip(ruta_zip, minis):
    """saca a .\\minis los 151, los Pikachu y la Poke Ball; no pisa lo que ya este ahi"""
    os.makedirs(minis, exist_ok=True)
    sacados = 0
    with zipfile.ZipFile(ruta_zip) as z:
        for n in z.namelist():
            destino = None
            m = re.search(r'(?:^|/)pokemon-gen8/regular/([^/]+)\.png$', n)
            if m and (m.group(1) in NOMBRES or m.group(1).startswith('pikachu-')):
                destino = m.group(1) + '.png'
            elif re.search(r'(?:^|/)items/ball/poke\.png$', n):
                destino = 'ball.png'
            if destino and not os.path.exists(os.path.join(minis, destino)):
                with open(os.path.join(minis, destino), 'wb') as f:
                    f.write(z.read(n))
                sacados += 1
    print('  imagenes sacadas a %s: %d' % (minis, sacados))


def descargar(minis):
    print('Descargando PokeSprite (github.com/msikma/pokesprite)...')
    fd, tmp = tempfile.mkstemp(suffix='.zip')
    os.close(fd)
    try:
        pet = urllib.request.Request(URL, headers={'User-Agent': 'minis.py'})
        with urllib.request.urlopen(pet, timeout=120) as r, open(tmp, 'wb') as f:
            total = 0
            while True:
                trozo = r.read(1 << 16)
                if not trozo:
                    break
                f.write(trozo)
                total += len(trozo)
        print('  %d KB' % (total // 1024))
        sacar_del_zip(tmp, minis)
    finally:
        os.remove(tmp)


def etiquetas_de(cartuchos):
    entradas = []
    if os.path.isdir(cartuchos):
        for n in ('rojo', 'azul', 'amarillo'):
            for a in sorted(os.listdir(cartuchos)):
                base, ext = os.path.splitext(a)
                if base.lower() == n and ext.lower() in ('.png', '.jpg', '.jpeg', '.bmp'):
                    entradas.append((a.lower(), os.path.join(cartuchos, a)))
                    print('  etiqueta %s: %s' % (n, a))
                    break
    return entradas


def pegar(entradas, carpeta):
    """[n][largo del nombre][nombre][tamano LE][datos]... [tamano de todo LE]"PSCV" al final de cada .3dsx"""
    todo = bytearray([len(entradas)])
    for nombre, ruta in entradas:
        with open(ruta, 'rb') as f:
            datos = f.read()
        nb = nombre.encode('ascii')
        todo += bytes([len(nb)]) + nb + struct.pack('<I', len(datos)) + datos
    hechos = 0
    for x in ('pokestadium.3dsx', 'pokestadium_diag.3dsx'):
        p = os.path.join(carpeta, x)
        if not os.path.isfile(p):
            continue
        with open(p, 'rb') as f:
            b = f.read()
        largo = len(b)
        if largo > 8 and b[-4:] == b'PSCV':  # si ya tenia imagenes pegadas, se quitan primero
            viejo = struct.unpack('<I', b[-8:-4])[0]
            if viejo < largo - 8:
                largo -= 8 + viejo
        with open(p, 'wb') as f:
            f.write(b[:largo] + todo + struct.pack('<I', len(todo)) + b'PSCV')
        print('Listo: %s (%d imagen(es), %d KB mas)' % (x, len(entradas), len(todo) // 1024))
        hechos += 1
    return hechos


def main():
    ap = argparse.ArgumentParser(description='Pone tus minis y etiquetas en los .3dsx de esta carpeta.')
    ap.add_argument('--solo-pegar', action='store_true', help='no bajar nada')
    ap.add_argument('--zip', help='ZIP de PokeSprite ya descargado')
    ap.add_argument('--carpeta', default=AQUI, help='donde estan los .3dsx, minis y cartuchos (por omision, esta)')
    a = ap.parse_args()
    minis = os.path.join(a.carpeta, 'minis')
    cartuchos = os.path.join(a.carpeta, 'cartuchos')
    if a.zip:
        sacar_del_zip(a.zip, minis)
    elif not a.solo_pegar:
        png = buscar_png(minis)
        faltan = [n for i, n in enumerate(NOMBRES) if not any(k in png for k in (n, str(i + 1), '%03d' % (i + 1)))]
        if faltan or not any(k in png for k in BASE):
            try:
                descargar(minis)
            except Exception as e:  # sin red, sin permiso...: se sigue con lo que haya
                print('No se pudo descargar: %s' % e)
                print('Baja el ZIP a mano (Code > Download ZIP) y corre: py minis.py --zip <archivo.zip>')
    entradas = etiquetas_de(cartuchos)
    de_minis, cuantos = minis_de(buscar_png(minis))
    entradas += de_minis
    print('  minis encontrados: %d de 151' % cuantos)
    if not entradas:
        print('No hay imagenes en %s ni en %s.' % (minis, cartuchos))
        return 1
    if len(entradas) > 255:
        print('Son demasiadas imagenes.')
        return 1
    if pegar(entradas, a.carpeta) == 0:
        print('No encontre pokestadium.3dsx en %s.' % a.carpeta)
        return 1
    print('Ahora mandalo como siempre: .\\enviar_3ds.bat <ip>')
    return 0


if __name__ == '__main__':
    sys.exit(main())
