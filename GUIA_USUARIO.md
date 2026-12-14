# Mascota Pixel

## ¡Hola!

Mascota Pixel es una pequeña mascota interactiva con pantalla. Mírala, tócala y deja que te sorprenda con sus expresiones y rutinas.

## Primer uso: conectar al Wi-Fi

La mascota puede funcionar sin Internet. Con Wi-Fi también puede ajustar la hora y utilizar funciones que dependen de la hora local.

1. Enciéndela y espera unos 30 segundos si no consigue conectarse a una red conocida.
2. En los ajustes Wi-Fi del móvil, busca la red **Mascota-XXXX**. La clave es **MascotaXXXX**, usando los mismos cuatro caracteres que aparecen después del guion.
3. Si el móvil avisa de que esa red no tiene Internet, elige permanecer conectado.
4. Abre el navegador y visita **http://192.168.4.1**.
5. Elige el Wi-Fi de casa, escribe su contraseña y pulsa **Guardar y conectar**. La mascota guardará la red y se reiniciará para conectarse.

La red de casa debe ser Wi-Fi de **2,4 GHz**. La pantalla y la mascota siguen funcionando mientras no haya conexión; el portal de configuración no sustituye la animación.

## Controles

- **Deslizar horizontalmente:** cambiar entre la mascota y el reloj.
- **Tocar brevemente a la mascota:** se alegra.
- **Mantener el dedo sobre la mascota:** cierra los ojos con gusto y aparecen lentamente los corazones flotando bajo la cara.
- **Tocarla tres veces seguidas rápidamente:** puede fingir que se enfada.
- **Botón de luna, arriba a la derecha:** dormirla o despertarla manualmente.
- **Tocar a la mascota cuando duerme por la noche:** se mueve un poco, pero vuelve a dormir. Durante una siesta, el toque puede despertarla.

### Temporizador del reloj

1. Entra en el reloj deslizando horizontalmente.
2. Desliza hacia arriba o abajo sobre un dígito para ajustar el tiempo. De izquierda a derecha, los dígitos cambian **10 minutos, 1 minuto, 10 segundos y 1 segundo**.
3. Toca fuera de los dígitos para iniciar. Mientras corre, toca fuera de los dígitos para pausarlo o reanudarlo.
4. Mantén pulsado fuera de los dígitos para cancelar y volver al reloj. También puedes deslizar horizontalmente para salir.

## Una mascota con sus propios ratos

Cuando está despierta, la mascota parpadea y mira alrededor. Si lleva un rato sin que la atiendan, puede bostezar, sacar la lengua, aburrirse, ponerse somnolienta, jugar con una pelota o leer un libro. Estas reacciones son aleatorias y breves.

Con la hora local disponible, también puede:

- Dormirse aproximadamente entre las **22:30 y las 00:30** y despertarse entre las **07:00 y las 09:00**. La hora concreta cambia cada día.
- Echarse una siesta algunos días entre las **15:00 y las 17:00**. La probabilidad configurada es del 60 % y puede durar entre **1 h 5 min y 3 h**.
- Tomar café alrededor de las **08:00** y comer alrededor de las **15:00**.
- Llevar accesorios de invierno durante un rato aleatorio entre diciembre y febrero.
- Celebrar su cumpleaños el **3 de julio** y el **4 de agosto**, y el aniversario el día **3 de cada mes**.

Las rutinas y celebraciones se muestran en el modo mascota. La hora se sincroniza automáticamente cuando hay conexión a Internet; sin ella, puede usar la última hora guardada, que será aproximada.

## Actualizarla a distancia

Si la mascota está conectada a Internet, se puede actualizar sin traerla de vuelta. El proyecto ya incluye actualización remota, pero quien la prepare debe configurar el broker MQTT y la dirección HTTPS del firmware en su configuración privada. No compartas ni publiques las credenciales de esa configuración.

1. Compila el firmware para la misma placa y particiones de la mascota y publica el archivo `firmware.bin` en un enlace HTTPS descargable.
2. Configura la dirección de ese archivo como `OTA_URL` y deja la mascota conectada a su Wi-Fi.
3. Desde una aplicación cliente MQTT conectada al mismo broker, publica el mensaje `update` en `mascota/<MQTT_ID>/cmd` (sustituye `<MQTT_ID>` por el identificador configurado para esa mascota).
4. Comprueba el resultado en `mascota/<MQTT_ID>/ev`. La mascota mostrará el progreso y se reiniciará si la actualización termina correctamente.

La mascota debe estar encendida y conectada tanto al Wi-Fi como al broker MQTT. Si está desconectada, el comando no llegará; vuelve a enviarlo cuando aparezca conectada.

## Si algo no funciona

- **No aparece «Mascota-XXXX»:** espera medio minuto; el punto de acceso solo se inicia cuando la mascota no logra conectarse a ninguna red guardada.
- **No abre la página:** confirma que el móvil sigue conectado a la red Mascota y escribe `http://192.168.4.1` en el navegador.
- **No conecta al Wi-Fi de casa:** comprueba que sea una red de 2,4 GHz y vuelve a introducir la contraseña.
- **La hora o las rutinas no son correctas:** conecta la mascota a Internet para que sincronice la hora.

## Cuidado

Usa la mascota en un lugar seco y manipúlala con cuidado. Para limpiarla, desconéctala y utiliza un paño suave y seco. No la sumerjas en agua.
