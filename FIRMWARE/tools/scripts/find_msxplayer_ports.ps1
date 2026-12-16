Get-CimInstance -ClassName Win32_SerialPort |
    Where-Object { $_.PNPDeviceID -like 'USB\VID_0B49*PID_26D2*' } |
    Sort-Object DeviceID |
    Select-Object -ExpandProperty DeviceID
