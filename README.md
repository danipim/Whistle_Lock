# Whistle_Lock
OS Project - Expansion of Tone Detector project.


Origin: this project extends the baseline pitch detector provided by the SENG3400 course kit. Expansion work (RTX5 port, note matching, learn mode) begins after the baseline commit.

Event Queue
I chose a queue depth of 8 for the event queue, the waiting line of messages that FftTask and the timers send to LogicTask. FftTask can send a note message only after a note is held for 256 ms, and LogicTask takes each message out of the queue right away, so only a few messages will ever be waiting at once. A depth of 8 gives extra room in case a few messages arrive close together.

# Whistle Lock

A melody lock for the **STM32F407 Discovery board** (STM32F407G-DISC1), built on **Keil RTX5** (CMSIS-RTOS2). Teach the board a short whistled tune, and it unlocks only when it hears the same tune again.

SENG3400 Operating Systems final project · Tier A

---

## How to use it

| Step | Action | LED |
|---|---|---|
| 1. Learn | Press **B1** (blue button), whistle a tune of 2 to 8 notes, press **B1** again | Blue blinks while learning |
| 2. Locked | Nothing to do: the board keeps listening | Red |
| 3. Unlock | Whistle the same tune | Green for 10 s, then red again |

**Tips:** hold each note for about half a second, use clearly different notes, and keep gaps under 5 seconds. Whistling works more reliably than singing.

---

## How it works

1. The on-board microphone streams audio through **I2S2 + DMA** (16,000 samples per second).
2. Every 64 ms an **FFT** (Fast Fourier Transform) finds the strongest frequency between 60 and 2200 Hz.
3. The frequency becomes a **note number**: `note = 69 + 12 × log2(f / 440)` (note 60 = middle C, 262 Hz).
4. A note counts only if it is loud, clear, at or above note 60, and held for 192 ms.
5. The lock compares the **jumps** between notes (for example +7, then −3) with the stored tune, within ±2 note numbers. A tune played higher or lower still has the same jumps.

```mermaid
flowchart LR
    MIC[Microphone] --> DMA[DMA interrupt<br/>every 1 ms]
    DMA -->|thread flag| PDM[PdmTask<br/>bits to samples]
    PDM -->|thread flag<br/>every 64 ms| FFT[FftTask<br/>samples to note]
    FFT -->|message| Q[(logicEventQueue)]
    Q --> LOGIC[LogicTask<br/>learn or match]
    LOGIC -->|thread flag| UI[UiTask<br/>draw LEDs]
    B1[Button B1] -->|EXTI0 interrupt<br/>thread flag| UI
    LOGIC <-->|mutex| LS[(Lock state)]
    UI <-->|mutex| LS
```

There is no master loop. `main()` creates every RTOS object and task, then calls `osKernelStart()`, which never returns. Every task sleeps until an interrupt, a flag, a queue message or a timer wakes it.

---

## Feature map

### OS features

| Feature | Where | What it does |
|---|---|---|
| Threads (4 tasks) | `main.c` (`PdmTask`, `FftTask`), `logic_task.c` (`LogicTask`), `ui_task.c` (`UiTask`) | Separate jobs with separate deadlines |
| Thread flags | `audio_in.c`, `audio_in.h`, `ui_task.c`, `ui_task.h` | Interrupts and tasks wake one specific task |
| Message queue | `main.c` (`logicEventQueue`), `logic_events.h` | FftTask and the timers send events to LogicTask in order, without waiting |
| Mutex with priority inheritance | `main.c` (`lockStateMutex`, `osMutexPrioInherit`), `lock_state.c` | Protects the stored tune and mode shared by LogicTask and UiTask |
| Software timers | `main.c` (created), `logic_task.c`, `ui_task.c` (started) | Note gap (5 s, one-shot), relock (10 s, one-shot), blink (250 ms, periodic) |
| Delay | `ui_task.c` (`osDelay`) | 20 ms button debounce without busy-waiting |

### Hardware features

| Feature | Where | What it does |
|---|---|---|
| MP45DT02 MEMS microphone, I2S2, DMA1 Stream 3 | `audio_in.c` (`i2s2_init`, `HAL_I2S_MspInit`, `DMA1_Stream3_IRQHandler`) | Captures audio with no CPU copying |
| CRC unit | `audio_in.c` (`pdm_filter_init`) | Required by ST's PDM-to-PCM library |
| FPU + CMSIS-DSP FFT | `pitch_detect.c` (`Pitch_Process`) | 2048-point FFT every 64 ms |
| Button B1 on PA0, EXTI0 | `main.c` (`Button_Init`), `stm32f4xx_it.c` (`EXTI0_IRQHandler`), `ui_task.c` | Rising-edge interrupt for mode changes |
| LEDs PD12 to PD15 | `main.c` (`LED_Init`), `ui_task.c` (`DrawLeds`) | Green unlocked, red locked, blue learning |
| TIM6 | `stm32f4xx_hal_timebase_tim.c` | HAL 1 ms tick, so SysTick stays with RTX5 |

---

## Tasks and priorities

| Task | Priority | Woken by | Deadline | Job |
|---|---|---|---|---|
| `PdmTask` | `osPriorityHigh` | DMA half-buffer flag | 1 ms | PDM bits to 16 PCM samples |
| `FftTask` | `osPriorityAboveNormal` | `FLAG_HOP_READY` | 64 ms | FFT, note number, stable-note gate |
| `LogicTask` | `osPriorityNormal` | Queue message | Human time | Learn, match, unlock, relock |
| `UiTask` | `osPriorityNormal` | Button, state-changed or blink flag | Human time | Debounce, mode change, LEDs |

Interrupt handlers only set a thread flag and return (top half). All real work runs in tasks (bottom half). Timer callbacks only post a message or set a flag, because all RTX5 timers share one timer thread.

### Measured

| Measurement | Result |
|---|---|
| `g_audioErrors` (missed 1 ms deadlines) | 0 |
| `g_framesDropped` (skipped 64 ms hops) | 0 |
| PdmTask stack (Max of 3072 bytes) | 216 bytes, 2856 headroom |
| FftTask stack (Max of 3072 bytes) | 744 bytes, 2328 headroom |
| LogicTask stack | ____ |
| UiTask stack | ____ |

---

## Settings

| Setting | Value | File |
|---|---|---|
| `LOCK_NOTE_MIN` | 60 (middle C, 262 Hz) | `main.c` |
| `STABLE_FRAMES_REQUIRED` | 3 (192 ms) | `main.c` |
| `LEVEL_DIP_DB` | 3.0 dB | `main.c` |
| `MELODY_MAX_NOTES` | 8 | `lock_state.h` |
| `TOLERANCE_SEMITONES` | 2 | `logic_task.c` |
| `NOTE_GAP_MS` | 5000 | `logic_task.c` |
| `RELOCK_MS` | 10000 | `logic_task.c` |
| `BLINK_MS` | 250 | `ui_task.c` |
| `DEBOUNCE_MS` | 20 | `ui_task.c` |

---

## Building and flashing

Requirements: Keil MDK (µVision 5) with the STM32F4 device pack, and an STM32F407G-DISC1 board connected over USB.

1. Clone this repository.
2. Open `FrequencyID/MDK-ARM/FrequencyID.uvprojx` in Keil µVision.
3. Press **F7** to build. Expected: `0 Error(s), 0 Warning(s)`.
4. Press **F8** to download to the board.
5. Press the board's black **RESET** button, then follow "How to use it".

---

## Debugging

No printf is used. Values are read in the Keil **Watch** window (use View → Periodic Window Update to see them change while running).

| Variable | File | Shows |
|---|---|---|
| `g_noteNow` | `main.c` | Live frequency, note number, musical name, and whether it is above the floor |
| `g_noteLog`, `g_resultLog`, `g_noteLogCount` | `lock_state.c` | Last 16 notes and what happened to each (0 Ignored, 1 Accepted, 2 Unlocked, 3 Rejected) |
| `g_dbgMode`, `g_dbgMelody`, `g_dbgMelodyLength`, `g_dbgProgress` | `lock_state.c` | Copy of the private lock state |
| `g_audioErrors`, `g_framesDropped` | `audio_in.c`, `main.c` | Missed deadlines |

The **RTX RTOS** window shows each thread's state and stack usage.

---

## Limitations

- It is a secret-tune lock, not voice recognition: anyone whose sound produces the same jumps can open it.
- Singing is less reliable than whistling: a voice's harmonics can be picked as the note, and notes below middle C are dropped.
- A very short stored tune (2 notes) is easy to match by accident.
- The orange LED (PD13) is set by the original 440 Hz detector in `pitch_detect.c` and is not part of the lock.

---

## Repository layout

```
Core/Inc/      headers (lock_state.h, logic_events.h, note_conversion.h, ui_task.h, ...)
Core/Src/      sources (main.c, audio_in.c, pitch_detect.c, lock_state.c,
               melody_matcher.c, logic_task.c, ui_task.c, stm32f4xx_it.c, ...)
FrequencyID/MDK-ARM/   Keil project (FrequencyID.uvprojx), note_conversion.c, RTE (RTX5 config)
```