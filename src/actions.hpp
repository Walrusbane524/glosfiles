#pragma once

// Acoes abstratas de entrada. O teclado e o gamepad produzem estas acoes.
enum class Action {
    None = 0,
    Up,
    Down,
    Left,
    Right,
    Ok,        // botao fisico A
    Back,      // botao fisico B
    Copy,      // botao X
    Move,      // botao Y
    PageUp,    // botao L
    PageDown,  // botao R
    Menu,      // botao Start
    Places     // botao Select
};
