#pragma once
enum class TradeError {
    None = 0,
    InvalidCount,
    UnknownGoods,
    WrongLocation,
    NotEnoughCash,
    NotEnoughSlot,
    QuotaExceeded,
    NotOwned,
};
