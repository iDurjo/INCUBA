# Incubador Huevo

## Conexión BLE

La ESP32 anuncia el dispositivo como `Huevo_ESP32` y ofrece un servicio BLE
tipo UART:

| Uso | UUID |
| --- | --- |
| Servicio | `6E400001-B5A3-F393-E0A9-E50E24DCCA9E` |
| Recibir comandos (escritura) | `6E400002-B5A3-F393-E0A9-E50E24DCCA9E` |
| Enviar datos (notificaciones) | `6E400003-B5A3-F393-E0A9-E50E24DCCA9E` |

La aplicación web envía `INICIA:<identidad>` y `ESTADO:<identidad>`, donde la
identidad persistente de 12 caracteres hexadecimales distingue el navegador de
cada móvil y mantiene cada escritura BLE dentro del límite habitual de 20
bytes. También se admiten `STOP` y `ESTADO` sin identidad; las consultas sin
la identidad correcta nunca reciben los datos de una criatura eclosionada.
No se requiere salto de línea. La ESP32 admite un cliente conectado a la vez.
La identidad que inicia el ciclo es la única que recibe la criatura, incluso
si se desconecta y vuelve a conectarse. Un ciclo nuevo asigna la criatura a su
nuevo iniciador; si otro móvil debe iniciar tras una eclosión, primero hay que
usar `STOP` para descartar el resultado anterior. `STOP` cancela el ciclo y
borra sus acumulados y asignación.
Una desconexión BLE no detiene la incubación; apagar o reiniciar la ESP32 sí
inicia un ciclo nuevo.

La duración se cambia en `src/main.cpp`, modificando
`DURACION_INCUBACION_MINUTOS` (ahora configurada en 5 minutos). Cada lectura válida
del sensor incrementa el nivel de temperatura, humedad y luz correspondiente.
Al acabar, la ESP32 elige el nivel más frecuente de cada sensor y, si hay
empate, el nivel observado más recientemente. La combinación resultante
selecciona una de las 27 criaturas.

## Proyecto PlatformIO

El firmware está en `src/main.cpp` y se configura en `platformio.ini`.
Compila para la ESP32 con `pio run -e esp32dev`; para aplicar los cambios de
asignación de criaturas, después hay que cargar el firmware en la placa.

## Aplicación web Android

La página independiente está en `web/index.html`. El repositorio de GitHub
Pages conserva una copia en su `index.html` raíz para servirla desde HTTPS.
Mantén ambas copias sincronizadas. Ábrela en un navegador compatible con Web
Bluetooth, por ejemplo Chrome para Android. La API Bluetooth no está disponible
al abrir el archivo directamente desde el sistema de archivos. Desde la página:

Sitio publicado: <https://idurjo.github.io/INCUBA/>  
Repositorio web: <https://github.com/iDurjo/INCUBA>

1. Pulsa **Conectar ESP32** y selecciona `Huevo_ESP32`.
2. Usa **Iniciar incubación** o **Stop y reiniciar**.
3. Consulta las lecturas, la criatura nacida, la colección y el registro en
   sus respectivas pestañas.

La colección, el registro y la identidad de ese navegador se guardan en su
almacenamiento local. **Liberar** retira una criatura de la colección, pero
conserva su nacimiento en el registro; podrá volver a coleccionarse con otra
eclosión. No hay sincronización entre móviles ni copia en la nube.
