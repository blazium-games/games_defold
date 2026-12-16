if(NOT EXISTS "${JS}")
  message(FATAL_ERROR "missing ${JS}")
endif()
file(READ "${JS}" SOURCE)
foreach(origin IN ITEMS
    "https://api.blazium.online"
    "https://sapi.blazium.online"
    "https://login.blazium.online"
    "wss://lobby.blazium.online"
    "https://stun.blazium.online")
  string(FIND "${SOURCE}" "${origin}" AT)
  if(NOT AT EQUAL -1)
    message(FATAL_ERROR "HTML5 library must not call ${origin}")
  endif()
endforeach()
string(FIND "${SOURCE}" "window.Blazium" HOST)
string(FIND "${SOURCE}" "/blazium/token" TOKEN)
if(HOST EQUAL -1 OR TOKEN EQUAL -1)
  message(FATAL_ERROR "HTML5 library must use window.Blazium and /blazium/token")
endif()
