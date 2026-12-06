# Trenes para Game Boy Advance

Versión GBA del juego (`trenes.gba`), con el mismo generador de tableros que la app.

## Controles

| Botón | Acción |
|---|---|
| Cruceta | Mover el cursor |
| A | Poner la pieza elegida (o quitar la vía que haya) |
| B | Cambiar de tipo de vía (también R; L va hacia atrás) |
| START | ¡Arranca! (mantén A durante el viaje para ir rápido) |
| SELECT | Pausa: quitar todas las vías, nuevo tablero, menú |

## Compilar

Necesita `gcc-arm-none-eabi` y Python con Pillow (no hace falta devkitPro):

```sh
make -C gba          # trenes.gba
make -C gba test     # trenes-test.gba: L+R coloca la solución (para pruebas)
```

GitHub Actions lo compila en cada push y lo publica junto al APK en la release `latest-apk`.
