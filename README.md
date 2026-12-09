# Half-Duplex Visible-Light Transceiver

Two STM32 nodes exchange text over a 600 baud visible-light link. Each board uses a red LED for transmission, a photodiode and analog circuit for reception, and an OLED to display incoming text. The project started on breadboards and was integrated into two custom PCBs. The farthest bidirectional passing point was 49 cm with the nominal 15° LED pair.

<img src="media/pcb-powered.jpg" width="520" alt="Powered custom transceiver PCB with the red transmit LED and OLED installed">

*Junyi Wu · PHYS 127AL Honors Contract*

## Demonstrations

| Demo | What it shows | Media |
| --- | --- | --- |
| Custom text | Node A sends `Hello from Node A!`. Node B logs the received text and Node A reports `Delivered`. | [Setup](media/demo-custom-text-setup.jpg) · [Console](media/demo-custom-text-console.png) · [Video](media/demo-custom-text-video.mp4) |
| Standalone receiver | Node A is connected to the computer. Node B runs from a 5 V USB power bank, displays the text on its OLED, and sends the optical acknowledgment back to A. | [Setup](media/standalone-reception-setup.jpg) · [Node A console](media/standalone-reception-console.png) · [Video](media/standalone-reception-video.mp4) |

## Hardware

The breadboard schematic and custom PCB were designed in EasyEDA Pro. To edit the design, import the [native `.epro2` project](hardware/vlc-transceiver-project.epro2) into EasyEDA Pro V3.

| Assembly | Schematic | Photos |
| --- | --- | --- |
| NUCLEO-G431KB breadboard prototype | [Full PDF](hardware/schematics/breadboard-schematic.pdf) · [PNG preview](media/Breadboard-Schematic.png) | [Prototype](media/breadboard-prototype.jpg) · [Powered setup](media/breadboard-prototype-powered.jpg) |
| STM32G431KB custom PCB | [Full PDF](hardware/schematics/pcb-schematic.pdf) · [PNG preview](media/PCB-Schematic.png) | [PCB with LED and OLED removed](media/pcb-bare.jpg) · [Powered PCB](media/pcb-powered.jpg) |

The fabrication and assembly files are available as a [Gerber ZIP](hardware/vlc-transceiver-gerbers.zip), [bill of materials](hardware/vlc-transceiver-bom.xlsx), and [pick-and-place file](hardware/vlc-transceiver-pick-and-place.xlsx).

### Transmitter

The TLC555 runs as an astable oscillator. The PCB timing network uses 1 kΩ, 15 kΩ, and 1 nF, which gives a nominal frequency of 46.5 kHz. The breadboard oscilloscope capture reads 43.254 kHz. At that frequency, one 600-baud bit lasts about 1.67 ms and spans roughly 72 carrier cycles. [Transmitter schematic detail](media/pcb-schematic-transmitter.png) · [Breadboard carrier capture](media/breadboard-carrier-43p25khz.jpg)

The STM32 drives the TLC555’s active-low RESET pin from the inverted USART1 TX signal. Idle and logical ones hold the timer in reset. A start bit or logical zero enables a carrier burst. An MMBT2222A transistor switches the LED current, and a 150 Ω series resistor limits it. The LED socket allows different emitters to use the same PCB driver.

### Receiver

| Stage | Function |
| --- | --- |
| Photodiode and transimpedance amplifier | A BPW46 turns incident light into current. The first half of the MCP6022 converts it to voltage with a 100 kΩ feedback resistor and a parallel 22 pF capacitor. A filtered 2.5 V reference biases the amplifier. |
| Gain and filtering | The second half of the MCP6022 provides a nominal gain of 3.2 V/V. The input high-pass corner is about 15.9 kHz and the output low-pass corner is about 103 kHz. The carrier lies between the two calculated corners. |
| Envelope detector | A BAT54 Schottky diode rectifies the carrier. The 68 kΩ and 2.2 nF discharge network gives a nominal time constant of about 150 µs, smoothing individual carrier cycles while following the bit transitions. |
| Comparator | The LM393 compares the envelope against the threshold set by R24. A carrier burst above threshold pulls the UART RX signal low. A 3.3 V pull-up restores the high level, and positive feedback adds hysteresis. |

[Photodiode, TIA, and gain stage](media/pcb-schematic-receiver-front-end.png) · [Envelope detector and comparator](media/pcb-schematic-envelope-comparator.png)

### PCB interfaces and test points

USB-C supplies the PCB through a TPS22918 load switch. An AP2112K generates 3.3 V for the STM32 and its local interfaces. The CH340C bridges USB to the console UART. The board also has a two-pin LED socket, a 3.3 V SSD1306 OLED header, and an SWD header.

| Interface | Settings |
| --- | --- |
| Optical link | USART1, PA9 TX and PA10 RX, 600 baud, 8N1. Only TX is inverted. |
| Local console | USART2 through CH340C, 115200 baud, 8N1, no flow control. |
| OLED | I²C over PA15 SCL and PB7 SDA. The firmware checks addresses `0x3C` and `0x3D`. |

| Test point | Signal | Test point | Signal |
| --- | --- | --- | --- |
| TP1 | 5 V | TP6 | Transimpedance output |
| TP2 | 3.3 V | TP7 | Filtered carrier |
| TP3 | GND | TP8 | Envelope |
| TP4 | `OPT_TX`, timer gate | TP9 | Comparator threshold input |
| TP5 | TLC555 output | TP10 | `OPT_RX`, recovered UART |

## Firmware and console

Both nodes run the same [STM32G431KB firmware](software/firmware/). The [browser console](software/console.html) sends text to the local board and displays its events. The microcontrollers handle framing, error checking, and acknowledgments over light.

### Program the boards

I programmed both custom PCBs over USB through their onboard CH340C USB-to-UART bridges.

To flash the [prebuilt HEX file](software/vlc-g431kb-600baud.hex), hold SW1 while plugging the board into your computer to enter the STM32 bootloader. In STM32CubeProgrammer, select the CH340C serial port in UART mode at 115200 baud, 8E1, with flow control off. After programming and verification, power-cycle with SW1 released. The SWD header also supports programming with an external ST-LINK.

### Run the console

Open the local `software/console.html` file directly in desktop Chrome or Edge. Use Both for a two-node session and connect each panel to its board’s port. Use A only if the other board is running from a 5 V USB supply. Send Test Text sends the literal ASCII string `00 / 55 / FF`. The text box accepts up to 64 bytes of printable ASCII.

A USB serial terminal works with the console UART settings above and CR, LF, or CRLF line endings. Use `:id` to check the node, `:status` to read the link counters, or `:send Hello from Node A!` to transmit a custom message. A receiving board connected to an ordinary 5 V USB supply can show messages on its OLED and return ACKs automatically.

### Optical frame format

```text
55 55 | D3 | TYPE | SEQ | LEN | PAYLOAD | CRC8 | 7E
```

- `55 55 D3` is the preamble and start marker. `7E` ends the frame.
- A data frame (`TYPE = 0x01`) carries 1–64 bytes. An ACK (`TYPE = 0x02`) has an empty payload and echoes the data frame’s sequence number.
- CRC-8 uses polynomial `0x07` and initial value `0x00` over `TYPE`, `SEQ`, `LEN`, and the payload.
- After transmitting, the node applies a 5 ms receive guard. A receiver schedules the ACK about 16 ms after accepting a frame. The sender waits up to 320 ms and can retransmit up to three times with a randomized backoff. A duplicate frame within the suppression window can be acknowledged again without displaying its text twice.

## PCB range tests

The boards were aligned face to face with a matching pair of LEDs. Each point passed when the Send Test Text button produced three consecutive deliveries from A to B and three from B to A. The receiving console logged the correct text for each send, and the sending console showed `Delivered`. The console screenshots record all six exchanges. Each short clip shows the final transmission at that point.

| Nominal viewing angle and LED model | Nearest passing point | Farthest passing point |
| --- | --- | --- |
| 60° · Kingbright `WP7083SED/J3` | 2 cm · [Setup](media/range-60deg-near-2cm-setup.jpg) · [Logs](media/range-60deg-near-2cm-console.png) · [Video](media/range-60deg-near-2cm-video.mp4) | 11 cm · [Setup](media/range-60deg-far-11cm-setup.jpg) · [Logs](media/range-60deg-far-11cm-console.png) · [Video](media/range-60deg-far-11cm-video.mp4) |
| 30° · Cree LED `C503B-RCN-CW0Z0AA2` | 3.5 cm · [Setup](media/range-30deg-near-3p5cm-setup.jpg) · [Logs](media/range-30deg-near-3p5cm-console.png) · [Video](media/range-30deg-near-3p5cm-video.mp4) | 30 cm · [Setup](media/range-30deg-far-30cm-setup.jpg) · [Logs](media/range-30deg-far-30cm-console.png) · [Video](media/range-30deg-far-30cm-video.mp4) |
| 15° · Cree LED `C503B-RAN-CZ0C0AA1` | 6 cm · [Setup](media/range-15deg-near-6cm-setup.jpg) · [Logs](media/range-15deg-near-6cm-console.png) · [Video](media/range-15deg-near-6cm-video.mp4) | 49 cm · [Setup](media/range-15deg-far-49cm-setup.jpg) · [Logs](media/range-15deg-far-49cm-console.png) · [Video](media/range-15deg-far-49cm-video.mp4) |

The 15° pair occasionally delivered messages beyond 49 cm, where alignment was difficult and delivery was intermittent. The table reports the endpoints that passed the six-send criterion under the test conditions. The three LED models differ in optical output as well as viewing angle.

## Optical obstruction tests

A sender’s `Delivered` status confirms that the return ACK reached it. The receiver’s log shows whether the forward text arrived when the sender reports a failure.

| Obstruction | Receiver log | Sender status | Media |
| --- | --- | --- | --- |
| Forward data path blocked | No new message | `Delivery failed` | [Setup](media/blocked-data-path-setup.jpg) · [Console](media/blocked-data-path-console.png) · [Video](media/blocked-data-path-video.mp4) |
| Return ACK path blocked | Text received | `Delivery failed` | [Setup](media/blocked-ack-path-setup.jpg) · [Console](media/blocked-ack-path-console.png) · [Video](media/blocked-ack-path-video.mp4) |

## Build and software tests

The [Makefile](software/Makefile) builds `build/vlc-g431kb-600baud.hex` using the Arm GNU toolchain (`arm-none-eabi-gcc` and `arm-none-eabi-objcopy`). The ELF and linker map are saved with the same base name in `build/`. Run the build from `software/`:

```sh
cd software
make
```

From the same folder, run the [firmware link tests](software/tests/test_link.c) with a host C compiler and the [console tests](software/tests/test_console.cjs) with Node.js:

```sh
make test
node tests/test_console.cjs
```

The firmware tests cover CRC checks, bidirectional data, retries, and duplicate suppression. The console tests use simulated serial ports to check text input, delivery status, and session handling.

## License

Original project materials are available under the [MIT License](https://opensource.org/license/mit).

## Acknowledgments

I am grateful to my PHYS 127AL instructor for guidance and feedback throughout this honors project.
