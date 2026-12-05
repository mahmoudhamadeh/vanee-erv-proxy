"""Single source of truth for the ERV proxy board: parts, footprints and nets.
Schematic and PCB are both generated from this file, so they cannot disagree."""

PROJECT = "erv_proxy"

# ref: (lib_id, value, footprint, description, mpn, digikey)
PARTS = {
    # Connectors (3.5 mm pitch screw terminals, wire entry from the board edge)
    "J1": ("Connector:Screw_Terminal_01x04", "ERV", "TerminalBlock_Phoenix:TerminalBlock_Phoenix_PT-1,5-4-3.5-H_1x04_P3.50mm_Horizontal"),
    "J2": ("Connector:Screw_Terminal_01x04", "SCREEN", "TerminalBlock_Phoenix:TerminalBlock_Phoenix_PT-1,5-4-3.5-H_1x04_P3.50mm_Horizontal"),
    "J3": ("Connector:Screw_Terminal_01x02", "NEST 24VAC", "TerminalBlock_Phoenix:TerminalBlock_Phoenix_PT-1,5-2-3.5-H_1x02_P3.50mm_Horizontal"),
    # Active parts
    "U1": ("erv_proxy:XIAO_ESP32C6", "XIAO ESP32-C6", "erv_proxy:XIAO_C6_Direct"),
    "U2": ("Regulator_Switching:R-78E5.0-1.0", "R-78E5.0-1.0", "Converter_DCDC:Converter_DCDC_RECOM_R-78E-0.5_THT"),
    "U3": ("Interface_UART:MAX3485", "MAX3485CPA+", "Package_DIP:DIP-8_W7.62mm_LongPads"),
    "U4": ("Interface_UART:MAX3485", "MAX3485CPA+", "Package_DIP:DIP-8_W7.62mm_LongPads"),
    "U5": ("Isolator:H11AA1", "H11AA1", "Package_DIP:DIP-6_W7.62mm_LongPads"),
    "K1": ("erv_proxy:AQW414", "AQW414", "Package_DIP:DIP-8_W7.62mm_LongPads"),
    "K2": ("erv_proxy:AQW214", "AQW214", "Package_DIP:DIP-8_W7.62mm_LongPads"),
    "K3": ("erv_proxy:AQW214", "AQW214", "Package_DIP:DIP-8_W7.62mm_LongPads"),
    "Q1": ("Transistor_BJT:2N3904", "2N3904", "Package_TO_SOT_THT:TO-92_Inline_Wide"),
    "Q2": ("Transistor_BJT:2N3904", "2N3904", "Package_TO_SOT_THT:TO-92_Inline_Wide"),
    # Indicators (3 mm)
    "D3": ("Device:LED", "PWR green", "LED_THT:LED_D3.0mm"),
    "D4": ("Device:LED", "BYPASS yellow", "LED_THT:LED_D3.0mm"),
    # Power
    "F1": ("Device:Polyfuse", "MF-R050", "Capacitor_THT:C_Disc_D7.5mm_W5.0mm_P5.00mm"),
    "D1": ("Device:D_Schottky", "1N5819", "Diode_THT:D_DO-41_SOD81_P5.08mm_Vertical_KathodeUp"),
    "D2": ("Device:D_Schottky", "1N5817", "Diode_THT:D_DO-41_SOD81_P5.08mm_Vertical_KathodeUp"),
    "C1": ("Device:C_Polarized", "22uF 35V", "Capacitor_THT:CP_Radial_D5.0mm_P2.00mm"),
    "C2": ("Device:C_Polarized", "22uF 35V", "Capacitor_THT:CP_Radial_D5.0mm_P2.00mm"),
    "C3": ("Device:C", "100nF", "Capacitor_THT:C_Disc_D3.8mm_W2.6mm_P2.50mm"),
    "C4": ("Device:C", "100nF", "Capacitor_THT:C_Disc_D3.8mm_W2.6mm_P2.50mm"),
    "C5": ("Device:C", "1uF", "Capacitor_THT:C_Disc_D3.8mm_W2.6mm_P2.50mm"),
    # Resistors (1/4 W, standing)
    "R1": ("Device:R", "4.7k", "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical"),
    "R2": ("Device:R", "4.7k", "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical"),
    "R3": ("Device:R", "1k", "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical"),
    "R4": ("Device:R", "1k", "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical"),
    "R5": ("Device:R", "10k", "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical"),
    "R6": ("Device:R", "10k", "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical"),
    "R7": ("Device:R", "680", "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical"),
    "R8": ("Device:R", "680", "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical"),
    "R9": ("Device:R", "680", "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical"),
    "R10": ("Device:R", "680", "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical"),
    "R11": ("Device:R", "120", "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical"),
    "R12": ("Device:R", "120", "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical"),
    "R13": ("Device:R", "3.3k 1/2W", "Resistor_THT:R_Axial_DIN0309_L9.0mm_D3.2mm_P5.08mm_Vertical"),
    "R14": ("Device:R", "1k", "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical"),
    "R15": ("Device:R", "10k", "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical"),
    "R16": ("Device:R", "680", "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical"),
    "R17": ("Device:R", "1.5k", "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical"),
    "R18": ("Device:R", "4.7k", "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical"),
    "R19": ("Device:R", "10k", "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical"),
    "JP1": ("Connector_Generic:Conn_01x02", "TERM A", "Connector_PinHeader_2.54mm:PinHeader_1x02_P2.54mm_Vertical"),
    "JP2": ("Connector_Generic:Conn_01x02", "TERM B", "Connector_PinHeader_2.54mm:PinHeader_1x02_P2.54mm_Vertical"),
    "H1": ("Mechanical:MountingHole", "M3", "MountingHole:MountingHole_3.2mm_M3"),
    "H2": ("Mechanical:MountingHole", "M3", "MountingHole:MountingHole_3.2mm_M3"),
    "H3": ("Mechanical:MountingHole", "M3", "MountingHole:MountingHole_3.2mm_M3"),
    "H4": ("Mechanical:MountingHole", "M3", "MountingHole:MountingHole_3.2mm_M3"),
}

# net name: list of "REF.pin"
NETS = {
    # 12 V from the ERV passes straight to the screen; the board taps it through F1 + D1
    "+12V_IN": ["J1.1", "J2.1", "F1.1"],
    "GND": ["J1.2", "J2.2", "U1.9", "U2.2", "C1.2", "C2.2", "U3.5", "U4.5", "C3.2", "C4.2",
            "Q1.1", "R2.2", "R5.2", "R6.2", "R8.2", "R10.2", "U5.4", "C5.2",
            "Q2.1", "R19.2", "D3.1", "D4.1"],
    "12V_FUSED": ["F1.2", "D1.2"],
    "+12V": ["D1.1", "C1.1", "U2.1", "R3.1", "R4.1"],
    "+5V": ["U2.3", "C2.1", "D2.2", "R17.1"],
    "5V_XIAO": ["D2.1", "U1.8"],
    "+3V3": ["U1.10", "U3.8", "U4.8", "C3.1", "C4.1", "R7.1", "R9.1", "R15.1", "R16.1"],
    # RS-485 wires at the terminals
    "ERV_A": ["J1.3", "K1.8", "K3.8"],
    "ERV_B": ["J1.4", "K1.6", "K3.6"],
    "SCR_A": ["J2.3", "K1.7", "K2.8"],
    "SCR_B": ["J2.4", "K1.5", "K2.6"],
    # Transceiver sides of the Form A PhotoMOS
    "BUSA_A": ["K3.7", "U3.6", "R7.2", "R11.1"],
    "BUSA_B": ["K3.5", "U3.7", "R8.1", "JP1.2"],
    "TERM_A": ["R11.2", "JP1.1"],
    "BUSB_A": ["K2.7", "U4.6", "R9.2", "R12.1"],
    "BUSB_B": ["K2.5", "U4.7", "R10.1", "JP2.2"],
    "TERM_B": ["R12.2", "JP2.1"],
    # PhotoMOS LED strings (12 V -> 1k -> K1 -> K2 -> K3 -> Q1)
    "LED1_1": ["R3.2", "K1.1"],
    "LED1_2": ["K1.2", "K2.1"],
    "LED1_3": ["K2.2", "K3.1"],
    "LED2_1": ["R4.2", "K1.3"],
    "LED2_2": ["K1.4", "K2.3"],
    "LED2_3": ["K2.4", "K3.3"],
    "LED_RET": ["K3.2", "K3.4", "Q1.3"],
    "LINK": ["U1.1", "R1.1", "R18.1"],
    "Q1_B": ["R1.2", "Q1.2", "R2.1"],
    # Indicators: PWR on whenever the XIAO's 3V3 is up; BYPASS on whenever LINK is low (Q2 shunts it when LINK is high)
    "PWR_LED": ["R16.2", "D3.2"],
    "BYP_LED": ["R17.2", "D4.2", "Q2.3"],
    "Q2_B": ["R18.2", "Q2.2", "R19.1"],
    # ESP <-> transceivers (XIAO ESP32-C6 pins; the three pins next to the antenna are left unused)
    "TX_A": ["U1.11", "U3.4"],
    "RX_A": ["U1.12", "U3.1"],
    "DE_A": ["U1.13", "U3.2", "U3.3", "R5.1"],
    "TX_B": ["U1.5", "U4.4"],
    "RX_B": ["U1.3", "U4.1"],
    "DE_B": ["U1.4", "U4.2", "U4.3", "R6.1"],
    # Nest 24 VAC call
    "NEST_1": ["J3.1", "R13.1"],
    "NEST_LED": ["R13.2", "U5.1", "R14.1"],
    "NEST_2": ["J3.2", "U5.2", "R14.2"],
    "NEST_IN": ["U1.2", "U5.5", "R15.2", "C5.1"],
}
NO_CONNECT = ["U1.6", "U1.7", "U1.14", "U5.3", "U5.6"]

POWER_NETS = ["+12V_IN", "GND", "12V_FUSED", "+12V", "+5V", "5V_XIAO"]

def pin_net():
    d = {}
    for n, pins in NETS.items():
        for p in pins:
            assert p not in d, f"{p} on two nets"
            d[p] = n
    return d
