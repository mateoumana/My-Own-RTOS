# My-Own-RTOS

Un sistema operativo de tiempo real (RTOS) escrito desde cero en C para microcontroladores **ARM Cortex-M4**, probado sobre una placa **NUCLEO-L476RG** (STM32L476RG). Incluye, como aplicación final, un **juego de Pong** para dos jugadores que corre sobre el propio RTOS.

El objetivo del proyecto es entender por dentro cómo funciona un RTOS: el cambio de contexto en ensamblador, el planificador por prioridades, los retardos por ticks y los mecanismos de sincronización entre tareas. No usa FreeRTOS ni ningún otro kernel.

---

## Contenido del repositorio

El repositorio contiene dos proyectos, que muestran la evolución del sistema operativo:

| Carpeta | Versión | Descripción |
|---|---|---|
| [`ledWithMyOwnRTOS/`](ledWithMyOwnRTOS) | **RTOS básico** | El núcleo mínimo: creación de tareas, planificador preemptivo por prioridades, cambio de contexto (SysTick y PendSV) y retardos con `taskDelay()`. Proyecto **bare-metal** (sin HAL), con acceso directo a registros, startup y linker script propios. Demo: 3 LEDs parpadeando a 0.5, 1 y 5 Hz y un botón con antirrebote que controla un cuarto LED, cada uno en su propia tarea. |
| [`pongGameRTOS/`](pongGameRTOS) | **RTOS completo + juego** | El sistema operativo ampliado con **mutex, semáforos y eventos** para comunicar y sincronizar tareas. Integrado con **STM32CubeMX + HAL**. Demo: **juego de Pong** con dos joysticks analógicos (ADC), pantalla **OLED SSD1306** por I2C, botón START/STOP y efectos de sonido con un **buzzer** por PWM. |

### ¿Qué agrega la versión completa?

| Funcionalidad | `ledWithMyOwnRTOS` (básico) | `pongGameRTOS` (completo) |
|---|:---:|:---:|
| Tareas con prioridad y planificador preemptivo | ✅ | ✅ |
| Cambio de contexto por tiempo (SysTick, 1 ms) | ✅ | ✅ |
| Cesión inmediata de la CPU (PendSV) | ✅ | ✅ |
| `taskDelay()` y tarea Idle | ✅ | ✅ |
| **Mutex**: exclusión mutua para proteger memoria y periféricos compartidos | — | ✅ |
| **Semáforos** contadores: limitar cuántas tareas usan un recurso a la vez | — | ✅ |
| **Eventos** (banderas de bits): avisar a una o varias tareas de que algo ocurrió | — | ✅ |
| HAL + CubeMX (`.ioc`), reloj a 80 MHz | — | ✅ |
| ADC, I2C, PWM y pantalla OLED SSD1306 | — | ✅ |

---

## Características del kernel

- **Planificador preemptivo por prioridades**
  - 16 niveles de prioridad (`0` = la más alta, `15` = la más baja).
  - Una cola FIFO de tareas listas por prioridad: las tareas con la misma prioridad se reparten la CPU por turnos (*round-robin*).
  - Siempre se ejecuta la tarea lista de mayor prioridad.
- **Tick del sistema con SysTick** a 1 kHz (1 tick = 1 ms, configurable con `RTOS_TICK_RATE_HZ`).
- **Cambio de contexto en ensamblador** mediante `SysTick_Handler` y `PendSV_Handler` (funciones `naked`):
  - el hardware apila automáticamente `R0-R3, R12, LR, PC, xPSR`;
  - el kernel guarda manualmente `R4-R11` y `EXC_RETURN`;
  - **SysTick** cambia de tarea cada 1 ms y suma 1 al contador de ticks;
  - **PendSV** se dispara por software (bit `PENDSVSET` del registro `ICSR`) para que una tarea ceda la CPU en cuanto se bloquea, sin esperar al siguiente tick.
- **Estados de tarea**: `TASK_READY` (en la cola de listos), `TASK_RUNNING` (en ejecución) y `TASK_BLOCKED` (esperando un `taskDelay()`, un mutex, un semáforo o un evento). Una tarea bloqueada sale de las colas del planificador y no consume CPU.
- **`taskDelay(ticks)`**: marca la tarea como `TASK_BLOCKED`, guarda el tiempo en su TCB (`taskSleepTime`) y llama a PendSV.
- **Tarea Idle** integrada: se ejecuta cuando no hay ninguna tarea lista; descuenta los ticks transcurridos a las tareas dormidas y devuelve a la cola de listos las que cumplen su `taskDelay()`.
- **Memoria 100 % estática**: el usuario reserva el TCB y el stack de cada tarea; el kernel no usa `malloc`.
- **Secciones críticas anidables**: `portableDisableInterrupts()` / `portableEnableInterrupts()` (`CPSID I` / `CPSIE I`) con un contador de anidamiento.
- **Estructuras propias**: lista doblemente enlazada (`list`) y cola FIFO (`queue`, con `queueCopy()`).
- **Sincronización entre tareas** *(solo en `pongGameRTOS`)*, todas con cola de espera propia: la tarea que no puede continuar se bloquea y no consume CPU.
  - **Mutex**: protege una zona de memoria o un periférico para que solo una tarea lo use a la vez. Al liberarlo, la primera tarea en espera lo recibe directamente.
  - **Semáforo contador**: deja pasar hasta `maxCount` tareas a la vez y bloquea a las siguientes hasta que alguna libere el recurso.
  - **Eventos** (15 bits por grupo): una tarea activa bits con `eventsSetEvent()` y otras esperan a que se active **cualquiera** (`eventsWaitAny()`) o **todos** (`eventsWaitAll()`) los bits indicados.
- **Códigos de error por módulo**: cada módulo tiene su propio rango (`0x100` a `0x900`: list, queue, task, scheduler, portable, rtos, mutex, semaphore y events), así que un código devuelto indica de qué módulo viene el error.

### Funcionamiento general

```mermaid
flowchart LR
    A[SysTick cada 1 ms] --> B[Guardar contexto<br/>R4-R11 + EXC_RETURN]
    P[PendSV<br/>taskDelay, mutex,<br/>semáforo o evento] --> B
    B --> C[schedulerGetNextTask]
    C --> D{¿Hay tareas listas?}
    D -- Sí --> E[Tarea de mayor prioridad<br/>primera de su cola FIFO]
    D -- No --> F[Tarea Idle<br/>despierta a las tareas<br/>cuyo taskDelay venció]
    E --> G[Restaurar contexto]
    F --> G
    G --> H[Retorno de excepción<br/>a la nueva tarea]
```

---

## Estructura del kernel

```
RTOS/
├── common.h      Configuración global (prioridades, tamaño de stack, tick)
├── myTypes.h     Tipos base (u8, u16, u32, u64, pv...) y códigos de error genéricos
├── rtos.c/h      rtosInit() / rtosStart()
├── Task.c/h      TCB, creación de tareas, taskDelay(), tarea Idle
├── Scheduler.c/h Colas de listos por prioridad y selección de la siguiente tarea
├── portable.c/h  Código dependiente del Cortex-M: SysTick, PendSV, cambio de contexto,
│                 habilitar/deshabilitar interrupciones (con anidamiento)
├── list.c/h      Lista doblemente enlazada
├── queue.c/h     Cola FIFO
├── mutex.c/h     Mutex                    (solo pongGameRTOS)
├── semaphore.c/h Semáforo contador        (solo pongGameRTOS)
└── events.c/h    Grupos de eventos        (solo pongGameRTOS)
```

En `ledWithMyOwnRTOS` los archivos están en `Inc/` y `Src/`; en `pongGameRTOS`, en `Core/Inc/RTOS/` y `Core/Src/RTOS/`.

### Configuración (`common.h` y `portable.h`)

| Parámetro | Valor | Significado |
|---|---|---|
| `RTOS_MAX_TASK_PRIORITIES` | `16` | Número de niveles de prioridad |
| `RTOS_MIN_STACK_SIZE` | `512` | Tamaño mínimo de stack por tarea (bytes) |
| `RTOS_TICK_RATE_HZ` | `1000` | Frecuencia del tick (Hz) |
| `PORTABLE_RTOS_SYSTEM_CLOCK` | `4000000` en `ledWithMyOwnRTOS` (MSI, sin PLL)<br/>`80000000` en `pongGameRTOS` (PLL) | Frecuencia del núcleo en Hz. **Debe coincidir con el reloj configurado en el micro**, o el tick no durará 1 ms. |

---

## Uso básico

```c
#include "common.h"

#define MS_TO_TICKS(ms)  ((u32)(ms) * RTOS_TICK_RATE_HZ / 1000U)

TCB_t myTaskLed;
u8    stackLed[RTOS_MIN_STACK_SIZE] __attribute__((aligned(8)));

void LedTask(void){
    for(;;){
        HAL_GPIO_TogglePin(GPIOA, GPIO_PIN_5);
        taskDelay(MS_TO_TICKS(500));   // bloquea la tarea y cede la CPU
    }
}

int main(void){
    HAL_Init();
    SystemClock_Config();
    // ... inicialización de periféricos ...

    rtosInit();
    taskCreate(&myTaskLed, LedTask, 0, stackLed, RTOS_MIN_STACK_SIZE, "LedTask");
    rtosStart();   // no retorna

    while(1){}
}
```

### Mutex: proteger datos compartidos

```c
Mutex_t dataMutex;
MutexInit(&dataMutex);         // antes de rtosStart()

// dentro de una tarea
MutexLock(&dataMutex);         // si otra tarea lo tiene, esta se bloquea
sharedData = newValue;
MutexUnlock(&dataMutex);
```

### Eventos: avisar a otra tarea

```c
#define EV_FRAME_READY  (1U << 0)

event_t frameEvents;
eventsInit(&frameEvents, 0);   // antes de rtosStart()

// tarea productora
eventsSetEvent(&frameEvents, EV_FRAME_READY);

// tarea consumidora
eventsWaitAny(&frameEvents, EV_FRAME_READY);   // duerme hasta que se active el bit
eventsClearEvent(&frameEvents, EV_FRAME_READY);
```

### Semáforo: limitar el acceso a un recurso

```c
semaphore_t sem;
semaphoreInit(&sem, 2, 0);     // máximo 2 tareas a la vez, ninguna dentro al inicio

semaphoreLock(&sem);           // entra; la tercera tarea se bloquea
// ... usar el recurso ...
semaphoreUnlock(&sem);         // sale y despierta a la siguiente en espera
```

> **Importante:**
> - Toda tarea debe bloquearse en cada ciclo (`taskDelay()`, mutex, semáforo o evento). La tarea Idle es la que despierta a las tareas dormidas, y solo se ejecuta cuando no hay ninguna tarea lista: una tarea que espera con un bucle activo deja a las demás bloqueadas para siempre.
> - Dentro de las tareas usa `taskDelay()` en lugar de `HAL_Delay()`. `HAL_Delay()` es una espera activa que mantiene ocupada la CPU.
> - `eventsWaitAny()` y `eventsWaitAll()` siempre bloquean, aunque el bit ya esté activo. Para no perder un aviso, comprueba el bit y llama a la espera dentro de una sección crítica, como hace `eventsWaitAndTake()` en `pongGameRTOS/Core/Src/main.c`.

---

## Juego de Pong (`pongGameRTOS`)

Pong para dos jugadores sobre una pantalla OLED de 128×64 px. Cada jugador mueve su paleta con un joystick, y gana el primero que llega a **5 puntos**.

- **Pantalla de inicio**: título y "Presiona START". Las paletas ya se mueven, para probar los joysticks.
- **Partida**: la bola sale desde el centro, a una altura y en un sentido aleatorios. Rebota en las paredes y en las paletas; el ángulo de salida depende de en qué mitad de la paleta pega, con una componente aleatoria para que el juego no sea determinista. Después de cada punto hay 1 s de pausa antes del siguiente saque.
- **Fin del juego**: muestra el marcador y el ganador. El botón START/STOP también termina la partida en cualquier momento, y vuelve a empezar desde la pantalla final.
- **Sonido**: efectos distintos para rebote en pared, rebote en paleta, inicio, punto y fin de la partida.

### Arquitectura de tareas

| Tarea | Prioridad | Periodo | Función |
|---|:---:|---|---|
| `SoundTask` | 1 (la más alta) | Espera eventos | Toca el efecto de sonido pedido en el buzzer (PWM con TIM2). Si llegan varios a la vez, toca el más importante. |
| `InputTask` | 2 | 10 ms | Lee los dos joysticks por ADC y el botón con antirrebote. |
| `GameTask` | 3 | 30 FPS | Física de la bola, colisiones, marcador y estados del juego. |
| `RenderTask` | 4 (la más baja) | Espera eventos | Dibuja el frame y lo envía por I2C a la pantalla (~25 ms por frame). Es la única tarea que usa el bus I2C. |

```mermaid
flowchart LR
    IN[InputTask<br/>prio 2 · 10 ms] -- inputMutex --> I[(input<br/>joysticks)]
    IN -- evento EV_BTN_PRESSED --> G
    I --> G[GameTask<br/>prio 3 · 30 FPS]
    G -- gameMutex --> S[(game<br/>estado del juego)]
    G -- evento EV_FRAME_READY --> R[RenderTask<br/>prio 4]
    S --> R
    G -- eventos de sonido --> SND[SoundTask<br/>prio 1]
    R --> OLED[OLED SSD1306<br/>I2C1]
    SND --> BZ[Buzzer<br/>TIM2 PWM]
```

- **Mutex**: `inputMutex` protege las lecturas de los joysticks e `gameMutex` el estado del juego. `GameTask` trabaja sobre una copia privada y solo toma el mutex para publicarla; `RenderTask` copia el estado y dibuja sin retener el mutex.
- **Eventos**: `inputEvents` (botón), `frameEvents` (frame listo) y `soundEvents` (un bit por efecto de sonido).

### Notas sobre CubeMX

El RTOS necesita para sí mismo `SysTick_Handler` y `PendSV_Handler`, así que el `.ioc` está configurado así:

- **SYS → Timebase Source = TIM6**: HAL usa TIM6 para `HAL_GetTick()` / `HAL_Delay()`, y SysTick queda reservado para el RTOS.
- **NVIC → Code generation**: *Generate IRQ handler* **desactivado** para *System tick timer* y *Pendable request for system service*.
- En `main()`, PendSV y SysTick se configuran con la **prioridad más baja (15)**, para que el cambio de contexto nunca interrumpa a otra rutina de interrupción.

Si se regenera código con CubeMX, hay que mantener esas opciones; de lo contrario aparecerán errores de *multiple definition* al enlazar. El código propio en `main.c` debe ir dentro de los bloques `/* USER CODE BEGIN ... */ /* USER CODE END ... */` para que CubeMX no lo borre.

---

## Hardware

- **Placa:** NUCLEO-L476RG (STM32L476RG, Cortex-M4F, 1 MB Flash, 128 KB RAM)
- **Solo en `pongGameRTOS`:** pantalla OLED SSD1306 128×64 por I2C (dirección `0x3C`), 2 joysticks analógicos (solo se usa el eje Y), 1 buzzer **pasivo** y 1 pulsador.

### Conexiones de `ledWithMyOwnRTOS`

| Señal | Pin MCU | Conector Arduino |
|---|---|---|
| LED 1 (0.5 Hz) | PB4 | D5 |
| LED 2 (1 Hz) | PB5 | D4 |
| LED 3 (5 Hz) | PB3 | D3 |
| LED 4 (sigue al botón) | PB10 | D6 |
| Botón (activo en bajo, pull-up interno) | PA8 | D7 |

### Conexiones de `pongGameRTOS`

| Señal | Pin MCU | Conector Arduino | Periférico |
|---|---|---|---|
| Joystick 1, eje Y | PA0 | A0 | ADC1 canal 5 |
| Joystick 2, eje Y | PA1 | A1 | ADC1 canal 6 |
| Botón START/STOP (activo en bajo, pull-up interno) | PA8 | D7 | GPIO |
| Buzzer pasivo | PB10 | D6 | TIM2 CH3 (PWM) |
| SSD1306 SCL | PB8 | D15 | I2C1 |
| SSD1306 SDA | PB9 | D14 | I2C1 |

Los joysticks y la pantalla se alimentan a **3.3 V**.

---

## Compilación y carga

### Requisitos

- [VS Code](https://code.visualstudio.com/) con la extensión **STM32Cube for Visual Studio Code**
  (instala automáticamente CMake, Ninja y la toolchain `arm-none-eabi-gcc` como *bundles*).
- [STM32CubeMX](https://www.st.com/en/development-tools/stm32cubemx.html) (solo para modificar `pongGameRTOS.ioc`).
- Drivers ST-Link (o un J-Link).

### Pasos

1. Clona el repositorio:
   ```bash
   git clone https://github.com/mateoumana/My-Own-RTOS.git
   ```
2. En VS Code, abre la carpeta del proyecto que quieras (`ledWithMyOwnRTOS` o `pongGameRTOS`).
3. Si la extensión lo pide, usa **STM32Cube: Set Up STM32Cube project(s)** para que configure las herramientas.
4. Selecciona el preset **Debug** y compila (**CMake: Build** o `F7`).
5. Conecta la Nucleo por USB y depura / carga con **F5**.

---

## Limitaciones conocidas

- La tarea Idle es la que despierta a las tareas dormidas, así que **todas las tareas deben bloquearse** en cada ciclo (ver *Uso básico*).
- Todas las tareas usan el **MSP** (*Main Stack Pointer*); no hay separación entre stack de tareas (PSP) y stack del kernel.
- **No se guarda el contexto de la FPU**: las tareas no deberían usar operaciones en coma flotante.
- El mutex no tiene herencia de prioridad (posible inversión de prioridad).
- `taskDelete()`, `taskSuspend()`, `taskResume()` y `taskYield()` están declaradas, pero todavía solo validan sus parámetros.

---

## Hoja de ruta

- [x] RTOS básico con planificador preemptivo, `taskDelay()` y tarea Idle
- [x] Mutex, semáforos y eventos
- [x] Juego de Pong sobre el SSD1306
- [ ] Uso de PSP para las tareas y MSP para el kernel
- [ ] Guardado del contexto de la FPU
- [ ] Herencia de prioridad en el mutex
- [ ] Implementar `taskDelete()`, `taskSuspend()` y `taskResume()`

---

## Créditos

- Librería del SSD1306: [afiskon/stm32-ssd1306](https://github.com/afiskon/stm32-ssd1306) (licencia MIT).
- HAL y CMSIS: STMicroelectronics / ARM.

Proyecto desarrollado para la asignatura de **Sistemas Operativos de Tiempo Real (SOTR)**.
