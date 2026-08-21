py -3 generate_wix_v3.py build.json -o dist/wix/lang.wxs
candle -nologo -ext "%WIX%\bin\WixUIExtension.dll" dist/wix/lang.wxs -out dist/wix/lang.wixobj

light -nologo -ext "%WIX%\bin\WixUIExtension.dll" -cultures:zh-cn -out dist/wix/lang-1.0.0.msi dist/wix/lang.wixobj