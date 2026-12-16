# agregar_portadas.ps1 [carpeta de etiquetas] [carpeta de minis]      (agregar_minis.bat llama a este mismo)
# Pega TUS imagenes al final de pokestadium.3dsx y pokestadium_diag.3dsx (los de esta carpeta):
#  - Etiquetas de los cartuchos: en .\cartuchos, hasta tres imagenes PNG, JPG o BMP llamadas rojo, azul y amarillo.
#  - Minis del tablero de batalla: en .\minis, un PNG por Pokemon con su nombre en ingles (bulbasaur.png, mr-mime.png,
#    nidoran-f.png...) o su numero (25.png o 025.png). Tambien sirve poner ahi la carpeta completa de PokeSprite:
#    se buscan en pokemon-gen8\regular. La base va como ball.png (o items\ball\poke.png de PokeSprite).
#    La del rival, si quieres otra: ball_rival.png. La de transicion (mientras el Pokemon no ha salido): ball_swap.png.
#    El Pikachu de Yellow (el inicial, con su entrenador original) usa otro mini: pikachu-yellow.png si lo pones tu;
#    si no, pikachu-starter.png o pikachu-original-cap.png de PokeSprite. Sin ninguno, sale el Pikachu normal.
#  - minis.py hace lo mismo con Python y ademas puede bajar PokeSprite a esta PC.
# Luego manda el .3dsx como siempre (enviar_3ds.bat): al arrancar, el juego ajusta las imagenes y las guarda en la SD
# (3ds/pokestadium/cartuchos). Se quedan guardadas: no hace falta repetirlo con las siguientes compilaciones.
param([string]$Carpeta = (Join-Path $PSScriptRoot 'cartuchos'), [string]$Minis = (Join-Path $PSScriptRoot 'minis'))
$ErrorActionPreference = 'Stop'
$nombres = 'bulbasaur,ivysaur,venusaur,charmander,charmeleon,charizard,squirtle,wartortle,blastoise,caterpie,metapod,butterfree,weedle,kakuna,beedrill,pidgey,pidgeotto,pidgeot,rattata,raticate,spearow,fearow,ekans,arbok,pikachu,raichu,sandshrew,sandslash,nidoran-f,nidorina,nidoqueen,nidoran-m,nidorino,nidoking,clefairy,clefable,vulpix,ninetales,jigglypuff,wigglytuff,zubat,golbat,oddish,gloom,vileplume,paras,parasect,venonat,venomoth,diglett,dugtrio,meowth,persian,psyduck,golduck,mankey,primeape,growlithe,arcanine,poliwag,poliwhirl,poliwrath,abra,kadabra,alakazam,machop,machoke,machamp,bellsprout,weepinbell,victreebel,tentacool,tentacruel,geodude,graveler,golem,ponyta,rapidash,slowpoke,slowbro,magnemite,magneton,farfetchd,doduo,dodrio,seel,dewgong,grimer,muk,shellder,cloyster,gastly,haunter,gengar,onix,drowzee,hypno,krabby,kingler,voltorb,electrode,exeggcute,exeggutor,cubone,marowak,hitmonlee,hitmonchan,lickitung,koffing,weezing,rhyhorn,rhydon,chansey,tangela,kangaskhan,horsea,seadra,goldeen,seaking,staryu,starmie,mr-mime,scyther,jynx,electabuzz,magmar,pinsir,tauros,magikarp,gyarados,lapras,ditto,eevee,vaporeon,jolteon,flareon,porygon,omanyte,omastar,kabuto,kabutops,aerodactyl,snorlax,articuno,zapdos,moltres,dratini,dragonair,dragonite,mewtwo,mew'.Split(',')
$entradas = @()   # cada una: @{ Nombre = 'como se llama dentro'; Archivo = ruta }
if (Test-Path $Carpeta) {
    foreach ($n in 'rojo', 'azul', 'amarillo') {
        $f = Get-ChildItem -Path $Carpeta -File | Where-Object { $_.BaseName -ieq $n -and $_.Extension -imatch '^\.(png|jpg|jpeg|bmp)$' } | Select-Object -First 1
        if ($f) { $entradas += @{ Nombre = $f.Name.ToLower(); Archivo = $f.FullName }; Write-Host ("  etiqueta {0}: {1}" -f $n, $f.Name) }
    }
}
$cuantosMinis = 0
if (Test-Path $Minis) {
    # todos los PNG de la carpeta (y subcarpetas); se prefiere pokemon-gen8\regular y nunca los "shiny"
    $png = @{}
    foreach ($f in (Get-ChildItem -Path $Minis -Recurse -File -Filter *.png)) {
        if ($f.FullName -imatch '\\(shiny|female|right)\\') { continue }
        $k = $f.BaseName.ToLower()
        $bueno = ($f.FullName -imatch '(pokemon-gen8\\regular|\\items\\ball)\\') -or ($f.DirectoryName -ieq (Resolve-Path $Minis).Path)
        if (-not $png.ContainsKey($k) -or $bueno) { $png[$k] = $f.FullName }
    }
    for ($i = 0; $i -lt $nombres.Length; $i++) {
        $num = $i + 1
        $ruta = $null
        foreach ($k in @($nombres[$i], ('{0}' -f $num), ('{0:d3}' -f $num))) { if ($png.ContainsKey($k)) { $ruta = $png[$k]; break } }
        if ($ruta) { $entradas += @{ Nombre = ('mini_{0:d3}.png' -f $num); Archivo = $ruta }; $cuantosMinis++ }
    }
    foreach ($k in 'pikachu-yellow', 'pikachu-amarillo', 'pikachu-starter', 'pikachu-original-cap') { if ($png.ContainsKey($k)) { $entradas += @{ Nombre = 'mini_152.png'; Archivo = $png[$k] }; Write-Host ("  Pikachu de Yellow: {0}" -f $png[$k]); break } }
    foreach ($k in 'ball', 'pokeball', 'poke') { if ($png.ContainsKey($k)) { $entradas += @{ Nombre = 'ball.png'; Archivo = $png[$k] }; Write-Host ("  base: {0}" -f $png[$k]); break } }
    foreach ($k in 'ball_rival', 'ball-rival') { if ($png.ContainsKey($k)) { $entradas += @{ Nombre = 'ball_rival.png'; Archivo = $png[$k] }; Write-Host ("  base del rival: {0}" -f $png[$k]); break } }
    foreach ($k in 'ball_swap', 'ball-swap', 'ball_cambio', 'ball-cambio') { if ($png.ContainsKey($k)) { $entradas += @{ Nombre = 'ball_swap.png'; Archivo = $png[$k] }; Write-Host ("  base de transicion: {0}" -f $png[$k]); break } }
    Write-Host ("  minis encontrados: {0} de 151" -f $cuantosMinis)
}
if ($entradas.Count -eq 0) {
    if (!(Test-Path $Carpeta)) { New-Item -ItemType Directory -Path $Carpeta | Out-Null }
    if (!(Test-Path $Minis)) { New-Item -ItemType Directory -Path $Minis | Out-Null }
    Write-Host "No hay imagenes. Pon las etiquetas en $Carpeta y los minis en $Minis, y vuelve a correr esto."
    exit 1
}
if ($entradas.Count -gt 255) { Write-Host "Son demasiadas imagenes."; exit 1 }
$ms = New-Object System.IO.MemoryStream
$bw = New-Object System.IO.BinaryWriter($ms)
$bw.Write([byte]$entradas.Count)
foreach ($e in $entradas) {
    $nombre = [System.Text.Encoding]::ASCII.GetBytes($e.Nombre)
    $datos = [System.IO.File]::ReadAllBytes($e.Archivo)
    $bw.Write([byte]$nombre.Length)
    $bw.Write($nombre)
    $bw.Write([uint32]$datos.Length)
    $bw.Write($datos)
}
$bw.Flush()
$pegado = $ms.ToArray()
$hechos = 0
foreach ($x in 'pokestadium.3dsx', 'pokestadium_diag.3dsx') {
    $p = Join-Path $PSScriptRoot $x
    if (!(Test-Path $p)) { continue }
    $b = [System.IO.File]::ReadAllBytes($p)
    $largo = $b.Length
    # si ya tenia imagenes pegadas, se quitan primero
    if ($largo -gt 8 -and [System.Text.Encoding]::ASCII.GetString($b, $largo - 4, 4) -eq 'PSCV') {
        $viejo = [System.BitConverter]::ToUInt32($b, $largo - 8)
        if ($viejo -lt $largo - 8) { $largo = $largo - 8 - $viejo }
    }
    $fs = [System.IO.File]::Create($p)
    $fs.Write($b, 0, $largo)
    $fs.Write($pegado, 0, $pegado.Length)
    $fs.Write([System.BitConverter]::GetBytes([uint32]$pegado.Length), 0, 4)
    $fs.Write([System.Text.Encoding]::ASCII.GetBytes('PSCV'), 0, 4)
    $fs.Close()
    Write-Host ("Listo: {0} ({1} imagen(es), {2} KB mas)" -f $x, $entradas.Count, [int]($pegado.Length / 1024))
    $hechos++
}
if ($hechos -eq 0) { Write-Host "No encontre pokestadium.3dsx en $PSScriptRoot."; exit 1 }
Write-Host "Ahora mandalo como siempre: .\enviar_3ds.bat <ip>"
