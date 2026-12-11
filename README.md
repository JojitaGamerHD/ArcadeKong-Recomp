# Arcade Kong Recomp

Lanzador para Windows x64 de Donkey Kong para NES con la interfaz de Arcade Bros 1983 Recomp v1.0.9. NESRecomp ejecuta la ROM local mediante su intérprete. La revisión verificada es Donkey Kong (World) (Rev 1).

## Probar en Windows

1. Abre `ArcadeKongRecomp.exe` en la carpeta extraída o en `build/Release` si compilaste el código.
2. En **Cargar ROM**, elige tu copia `.nes`. El lanzador guarda la ruta y reproduce la música original del título con el volumen general del juego.
3. Elige **1 jugador** o **2 jugadores**, seguido de **Modo Estándar** o **Modo Arcade**. Mientras se inicia la partida, el lanzador muestra un breve contexto sobre Pauline y reproduce la melodía original de la ROM con el volumen general del juego.

Usa las flechas para moverte, **Z** para saltar y **Esc** o **R1** para abrir la pausa. Los controles se pueden cambiar en **Opciones → Controles**.

En **Pausa → Opciones → Colores**, puedes cambiar los tres tonos de Mario y guardar hasta ocho presets. En **Gráficos** puedes cambiar el marco, aplicar un filtro, activar bordes y sombras, ajustar la intensidad de las sombras y elegir el color de fondo. **Idioma** permite cambiar entre español e inglés.

En **Gráficos → Relación de aspecto**, **Estirar** llena el área disponible aunque esté activado el escalado entero. Si hay un marco, el juego ocupa todo su interior.

Windows x64 usa el mismo renderizador HLE con instrucciones SIMD que Arcade Bros.

Con **120** o **180 FPS**, el motor genera cuadros intermedios cuando puede reconstruir el movimiento a partir de los sprites de la NES. **INT** en el indicador de FPS mide esos cuadros. Audio, controles y lógica mantienen la cadencia original.

### Datos del portable en Windows

El ZIP contiene `ArcadeKongRecomp.exe` y `Bin`. Los recursos y SDL están en `Bin`, las instrucciones y las huellas SHA-256 en `Bin/Documentacion` y los avisos de terceros en `Bin/Licencias`. Al abrir el ejecutable, se crea `Datos` a su lado. Ahí quedan los ajustes y presets en `config.ini`, el récord en `kong-record.dat`, la ruta de la ROM en `rom.cfg`, las capturas de **F12** y los estados guardados en `saves`.

Para actualizar una instalación anterior, extrae el ZIP en la misma carpeta y abre el juego. El primer arranque copia los archivos antiguos a `Datos`, conserva los originales y da prioridad a lo que ya exista en `Datos`. Si extraes una versión nueva en otra carpeta, copia `Datos` junto al ejecutable nuevo. La ROM sigue en la ubicación que elegiste.

## Compilar

Usa Git, CMake y las herramientas de C++ de Visual Studio 2022 para Windows x64. Prepara estas revisiones limpias en `deps` o indica sus rutas con `NESRECOMP_ROOT` y `KONG_RECOMP_UI_ROOT`.

| Carpeta | Revisión |
| --- | --- |
| `deps/nesrecomp` | [NESRecomp 5a2eddee](https://github.com/mstan/nesrecomp/tree/5a2eddeecc646e9325bef53f3c711e119423f99c) |
| `deps/recomp-ui` | [recomp-ui 7c635c6b](https://github.com/RetroPortingToolKit/recomp-ui/tree/7c635c6b366a6e0d5d3c913a7fce6ec04dd9f256) |

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

CMake prepara copias de las dependencias bajo `build/d` y aplica los parches de la interfaz de Arcade Bros. [Arcade Bros 1983 Recomp v1.0.9](https://github.com/JojitaGamerHD/ArcadeBros1983-Recomp/releases/tag/v1.0.9)

## Música de fondo

La opción **Música de fondo** reproduce **Overworld Theme** de Louswan durante la partida. Reemplaza el acompañamiento de las vigas y los remaches y conserva los efectos de sonido, incluidos los resortes de la fase de ascensores. Las melodías de inicio, victoria, martillo y aviso de tiempo siguen sonando con el audio original. Para usar tu propia pista en Windows, coloca `stage1.m4a` en `Datos/Music`. Quita ese archivo para volver al tema incluido. [Pista y licencia CC0 1.0](https://opengameart.org/content/overworld-theme-0)

## Paquetes de prueba

En Windows, ejecuta `tools/crear_zip.ps1` después de compilar Release. Extrae la carpeta completa y abre `ArcadeKongRecomp.exe`.

En Android, la candidata 0.2.1-rc.1 instala los recursos del APK en la primera apertura. Los siguientes arranques reutilizan fuentes, imágenes y música. Si falta un recurso o cambia en una actualización, la app repone ese archivo.

En Android, instala el APK ARM64, abre **Cargar ROM** y selecciona tu copia de Donkey Kong para NES. Usa los controles físicos de la consola o un mando en el teléfono. **Relación de aspecto** permite elegir **Nativa**, **1:1**, **4:3**, **16:9** o **Estirar**. **Límite de FPS** ofrece **60** y **120**. El SDK, el NDK, SDL2, Ninja, un JDK y Python se pasan a `tools/android/crear_apk.ps1`.
