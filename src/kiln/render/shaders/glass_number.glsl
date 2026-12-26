// Tells the far sides of different glass apart. 0 is none. Half floats only hold small numbers.
float glass_number(uint material) {
    return float(material % 1024 + 1);
}
