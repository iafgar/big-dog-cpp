# AGENTS.md

## Restricciones

Nunca llevar a cabo operaciones destructivas como `git reset --hard` sin aprovación explícita del usuario. Nunca violar el sandbox actual ni el modelo de permisos. Si tienes dudas, detente y pregunta.

## Estilo

- Evita condiciones largas directamente dentro de `if(...)`: extrae la condición a una variable `B8` con nombre descriptivo y usa esa variable. Ejemplo:

```c
B8 draw_focus_ring = (box->flags & UI_BoxFlag_Focusable) &&
                     UI_KeyMatch(box->key, g_ui.focus_key) &&
                     g_ui.accessibility_mode;
if(draw_focus_ring)
{
    // ...
}
```

- No hagas un refactor masivo de la codebase para aplicar esta regla; síguela en el código nuevo o cuando toques una zona existente.