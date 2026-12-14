#pragma once
static HICON settingsIconSmall=NULL,settingsIconLarge=NULL;
static void PaintSettingsBackground(HWND h,HDC dc,HWND child=NULL){
    RECT area;
    if(GetClientRect(child?child:h,&area))FillRect(dc,&area,settingsBrush);
}
static void CreateSettingsTheme(HWND h){
    settingsIconSmall=(HICON)LoadImageW(appInstance,MAKEINTRESOURCEW(101),IMAGE_ICON,16,16,0);
    settingsIconLarge=(HICON)LoadImageW(appInstance,MAKEINTRESOURCEW(101),IMAGE_ICON,64,64,0);
    if(settingsIconSmall)SendMessageW(h,WM_SETICON,ICON_SMALL,(LPARAM)settingsIconSmall);
    if(settingsIconLarge)SendMessageW(h,WM_SETICON,ICON_BIG,(LPARAM)settingsIconLarge);
}
static void ReleaseSettingsTheme(){
    if(settingsIconSmall)DestroyIcon(settingsIconSmall);if(settingsIconLarge)DestroyIcon(settingsIconLarge);
    settingsIconSmall=settingsIconLarge=NULL;
}
