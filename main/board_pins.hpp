#pragma once

// PLCM-UES31S043H800V480C-U H1 connector. Cross TX/RX to the roaster.
namespace cubean::board {
constexpr int roasterTx = 33;
constexpr int roasterRx = 34;
constexpr int artisanTx = 58;
constexpr int artisanRx = 59;
constexpr int amplifierEnable = 47;
constexpr int roasterBaud = 9600;
constexpr int artisanBaud = 115200;
static_assert(roasterTx != roasterRx && roasterTx != artisanTx &&
              roasterRx != artisanRx && roasterTx != amplifierEnable &&
              roasterRx != amplifierEnable);
}
