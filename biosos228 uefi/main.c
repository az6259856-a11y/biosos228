
#include <efi.h>
#include <efilib.h>

#define MAX_INPUT 256
#define MAX_PATH_LEN 512

static EFI_FILE_HANDLE gRoot = NULL;
static EFI_FILE_HANDLE gCwd = NULL;
static EFI_HANDLE gImageHandle = NULL;
static EFI_HANDLE gDeviceHandle = NULL;
static CHAR16 gCurrentPath[MAX_PATH_LEN] = L"\\";
static UINTN gBackgroundColor = EFI_BLUE;
static UINTN gForegroundColor = EFI_LIGHTGRAY;

static VOID apply_colors(VOID) {
    ST->ConOut->SetAttribute(ST->ConOut,
        EFI_TEXT_ATTR(gForegroundColor, gBackgroundColor));
}

static VOID clear_screen(VOID) {
    apply_colors();
    ST->ConOut->ClearScreen(ST->ConOut);
}

static VOID print_line(CHAR16 *text) {
    Print(L"%s\r\n", text);
}

static BOOLEAN is_root_path(CHAR16 *path) {
    return (BOOLEAN)(
        StrCmp(path, L"\\") == 0 ||
        StrCmp(path, L"/") == 0
    );
}

static VOID normalize_path(CHAR16 *path) {
    UINTN i;

    for (i = 0; path[i] != L'\0'; i++) {
        if (path[i] == L'/')
            path[i] = L'\\';
    }
}

static BOOLEAN build_path(
    CHAR16 *input,
    CHAR16 *output,
    UINTN outputChars
) {
    if (!input || !input[0] || outputChars < 2)
        return FALSE;

    if (input[0] == L'\\' || input[0] == L'/') {
        if (StrLen(input) >= outputChars)
            return FALSE;

        StrCpy(output, input);
    }
    else if (StrCmp(gCurrentPath, L"\\") == 0) {
        if (StrLen(input) + 2 > outputChars)
            return FALSE;

        SPrint(
            output,
            outputChars * sizeof(CHAR16),
            L"\\%s",
            input
        );
    }
    else {
        if (StrLen(gCurrentPath) +
            StrLen(input) + 2 > outputChars)
            return FALSE;

        SPrint(
            output,
            outputChars * sizeof(CHAR16),
            L"%s\\%s",
            gCurrentPath,
            input
        );
    }

    normalize_path(output);
    return TRUE;
}

static EFI_STATUS init_filesystem(EFI_HANDLE ImageHandle) {
    EFI_STATUS status;
    EFI_LOADED_IMAGE *loadedImage = NULL;

    EFI_GUID loadedImageGuid = LOADED_IMAGE_PROTOCOL;
    EFI_GUID fsGuid = SIMPLE_FILE_SYSTEM_PROTOCOL;

    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fs = NULL;

    gImageHandle = ImageHandle;

    status = uefi_call_wrapper(
        BS->HandleProtocol,
        3,
        ImageHandle,
        &loadedImageGuid,
        (VOID **)&loadedImage
    );

    if (EFI_ERROR(status) || loadedImage == NULL)
        return EFI_ERROR(status) ? status : EFI_NOT_FOUND;

    gDeviceHandle = loadedImage->DeviceHandle;

    status = uefi_call_wrapper(
        BS->HandleProtocol,
        3,
        gDeviceHandle,
        &fsGuid,
        (VOID **)&fs
    );

    if (EFI_ERROR(status) || fs == NULL)
        return EFI_ERROR(status) ? status : EFI_NOT_FOUND;

    status = uefi_call_wrapper(
        fs->OpenVolume,
        2,
        fs,
        &gRoot
    );

    if (EFI_ERROR(status))
        return status;

    gCwd = gRoot;
    StrCpy(gCurrentPath, L"\\");

    return EFI_SUCCESS;
}

static VOID command_ls(VOID) {
    EFI_STATUS status;
    UINTN infoSize = 1024;

    EFI_FILE_INFO *info = AllocatePool(infoSize);

    if (!info) {
        print_line(L"Error: not enough memory.");
        return;
    }

    while (1) {
        UINTN size = infoSize;

        status = uefi_call_wrapper(
            gCwd->Read,
            3,
            gCwd,
            &size,
            info
        );

        if (EFI_ERROR(status) || size == 0)
            break;

        Print(
            L"%s%s\r\n",
            info->FileName,
            (info->Attribute & EFI_FILE_DIRECTORY)
                ? L"\\"
                : L""
        );
    }

    uefi_call_wrapper(gCwd->SetPosition, 2, gCwd, 0);
    FreePool(info);
}

static VOID command_pwd(VOID) {
    Print(L"%s\r\n", gCurrentPath);
}

static VOID command_cd(CHAR16 *path) {
    EFI_STATUS status;
    EFI_FILE_HANDLE newDir = NULL;
    EFI_FILE_INFO *info;

    UINTN infoSize = SIZE_OF_EFI_FILE_INFO + 512;
    CHAR16 fullPath[MAX_PATH_LEN];

    if (!path || !path[0]) {
        print_line(L"Usage: cd <path>");
        return;
    }

    if (is_root_path(path)) {
        if (gCwd && gCwd != gRoot)
            uefi_call_wrapper(gCwd->Close, 1, gCwd);

        gCwd = gRoot;
        StrCpy(gCurrentPath, L"\\");
        return;
    }

    if (!build_path(path, fullPath, MAX_PATH_LEN)) {
        print_line(L"Error: path is too long.");
        return;
    }

    status = uefi_call_wrapper(
        gRoot->Open,
        5,
        gRoot,
        &newDir,
        fullPath,
        EFI_FILE_MODE_READ,
        0
    );

    if (EFI_ERROR(status)) {
        print_line(L"Error: cannot open path.");
        return;
    }

    info = AllocatePool(infoSize);

    if (!info) {
        uefi_call_wrapper(newDir->Close, 1, newDir);
        print_line(L"Error: not enough memory.");
        return;
    }

    {
        UINTN size = infoSize;

        status = uefi_call_wrapper(
            newDir->GetInfo,
            4,
            newDir,
            &gEfiFileInfoGuid,
            &size,
            info
        );
    }

    if (EFI_ERROR(status) ||
        !(info->Attribute & EFI_FILE_DIRECTORY)) {

        FreePool(info);
        uefi_call_wrapper(newDir->Close, 1, newDir);

        print_line(L"Error: this is not a directory.");
        return;
    }

    FreePool(info);

    if (gCwd && gCwd != gRoot)
        uefi_call_wrapper(gCwd->Close, 1, gCwd);

    gCwd = newDir;
    StrCpy(gCurrentPath, fullPath);
}

static VOID command_echo(CHAR16 *text) {
    if (text)
        Print(L"%s\r\n", text);
    else
        Print(L"\r\n");
}

static VOID command_create(CHAR16 *name) {
    EFI_STATUS status;
    EFI_FILE_HANDLE file = NULL;

    if (!name || !name[0]) {
        print_line(L"Usage: create <filename>");
        return;
    }

    status = uefi_call_wrapper(
        gCwd->Open,
        5,
        gCwd,
        &file,
        name,
        EFI_FILE_MODE_READ |
        EFI_FILE_MODE_WRITE |
        EFI_FILE_MODE_CREATE,
        0
    );

    if (EFI_ERROR(status)) {
        print_line(
            L"Error: could not create file. The volume may be read-only."
        );
        return;
    }

    uefi_call_wrapper(file->Close, 1, file);
    print_line(L"File created.");
}

static VOID command_read(CHAR16 *name) {
    EFI_STATUS status;
    EFI_FILE_HANDLE file = NULL;
    CHAR8 buffer[128];

    if (!name || !name[0]) {
        print_line(L"Usage: read <filename>");
        return;
    }

    status = uefi_call_wrapper(
        gCwd->Open,
        5,
        gCwd,
        &file,
        name,
        EFI_FILE_MODE_READ,
        0
    );

    if (EFI_ERROR(status)) {
        print_line(L"Error: cannot open file.");
        return;
    }

    while (1) {
        UINTN size = sizeof(buffer);

        status = uefi_call_wrapper(
            file->Read,
            3,
            file,
            &size,
            buffer
        );

        if (EFI_ERROR(status) || size == 0)
            break;

        for (UINTN i = 0; i < size; i++) {
            if (buffer[i] == '\n')
                Print(L"\r\n");
            else if (buffer[i] != '\r')
                Print(L"%c", (CHAR16)(UINT8)buffer[i]);
        }
    }

    Print(L"\r\n");
    uefi_call_wrapper(file->Close, 1, file);
}

static VOID command_reboot(VOID) {
    print_line(L"Rebooting...");

    uefi_call_wrapper(
        RT->ResetSystem,
        4,
        EfiResetCold,
        EFI_SUCCESS,
        0,
        NULL
    );
}

static VOID command_shutdown(VOID) {
    print_line(L"Shutting down...");

    uefi_call_wrapper(
        RT->ResetSystem,
        4,
        EfiResetShutdown,
        EFI_SUCCESS,
        0,
        NULL
    );
}

static VOID command_run(CHAR16 *name) {
    EFI_STATUS status;

    EFI_FILE_HANDLE file = NULL;
    EFI_HANDLE childImage = NULL;

    EFI_DEVICE_PATH *devicePath;
    CHAR16 fullPath[MAX_PATH_LEN];

    if (!name || !name[0]) {
        print_line(L"Usage: run <file.efi>");
        return;
    }

    if (!build_path(name, fullPath, MAX_PATH_LEN)) {
        print_line(L"Error: path is too long.");
        return;
    }

    status = uefi_call_wrapper(
        gRoot->Open,
        5,
        gRoot,
        &file,
        fullPath,
        EFI_FILE_MODE_READ,
        0
    );

    if (EFI_ERROR(status)) {
        print_line(L"Error: EFI application not found.");
        return;
    }

    uefi_call_wrapper(file->Close, 1, file);

    devicePath = FileDevicePath(gDeviceHandle, fullPath);

    if (!devicePath) {
        print_line(L"Error: could not create device path.");
        return;
    }

    status = uefi_call_wrapper(
        BS->LoadImage,
        6,
        FALSE,
        gImageHandle,
        devicePath,
        NULL,
        0,
        &childImage
    );

    FreePool(devicePath);

    if (EFI_ERROR(status)) {
        Print(L"LoadImage failed: %r\r\n", status);
        return;
    }

    status = uefi_call_wrapper(
        BS->StartImage,
        3,
        childImage,
        NULL,
        NULL
    );

    if (EFI_ERROR(status))
        Print(L"StartImage failed: %r\r\n", status);

    uefi_call_wrapper(BS->UnloadImage, 1, childImage);

    apply_colors();
}

static VOID command_help(VOID) {
    print_line(L"Available commands:");

    print_line(L"  help             - Show this help");
    print_line(L"  ls               - List directory contents");
    print_line(L"  pwd              - Show current directory");
    print_line(L"  cd <path>        - Change directory");
    print_line(L"  create <name>    - Create an empty file");
    print_line(L"  read <name>      - Display a text file");
    print_line(L"  echo <text>      - Print text");
    print_line(L"  run <file.efi>   - Run an EFI application");
    print_line(L"  settings         - Open settings");
    print_line(L"  reboot           - Reboot the computer");
    print_line(L"  shutdown         - Shut down the computer");
    print_line(L"  exit             - Return to the main menu");
}

static VOID settings_menu(VOID) {
    static CHAR16 *names[] = {
        L"Black",
        L"Blue",
        L"Green",
        L"Cyan",
        L"Red",
        L"Magenta",
        L"Brown",
        L"Light Gray"
    };

    static UINTN colors[] = {
        EFI_BLACK,
        EFI_BLUE,
        EFI_GREEN,
        EFI_CYAN,
        EFI_RED,
        EFI_MAGENTA,
        EFI_BROWN,
        EFI_LIGHTGRAY
    };

    UINTN choice = 1;
    EFI_INPUT_KEY key;

    while (1) {
        clear_screen();

        Print(
            L"=== Settings ===\r\n\r\nBackground color: %s\r\n\r\n",
            names[gBackgroundColor < 8 ? gBackgroundColor : 1]
        );

        for (UINTN i = 0; i < 8; i++) {
            if (i == choice)
                Print(L" > %s\r\n", names[i]);
            else
                Print(L"   %s\r\n", names[i]);
        }

        Print(
            L"\r\nUse Up/Down arrows, Enter to apply, Esc to return.\r\n"
        );

        {
            UINTN index;

            uefi_call_wrapper(
                BS->WaitForEvent,
                3,
                1,
                &ST->ConIn->WaitForKey,
                &index
            );
        }

        if (EFI_ERROR(
            uefi_call_wrapper(
                ST->ConIn->ReadKeyStroke,
                2,
                ST->ConIn,
                &key
            )
        ))
            continue;

        if (key.ScanCode == SCAN_ESC)
            return;

        if (key.ScanCode == SCAN_UP)
            choice = (choice == 0) ? 7 : choice - 1;

        else if (key.ScanCode == SCAN_DOWN)
            choice = (choice + 1) % 8;

        else if (key.UnicodeChar == CHAR_CARRIAGE_RETURN) {
            gBackgroundColor = colors[choice];
            clear_screen();
        }
    }
}

static VOID command_shell(VOID) {
    CHAR16 input[MAX_INPUT];

    while (1) {
        apply_colors();

        Print(L"EFI:%s> ", gCurrentPath);

        input[0] = L'\0';

        uefi_call_wrapper(
            ST->ConIn->Reset,
            2,
            ST->ConIn,
            FALSE
        );

        UINTN pos = 0;
        EFI_INPUT_KEY key;

        while (1) {
            UINTN index;

            uefi_call_wrapper(
                BS->WaitForEvent,
                3,
                1,
                &ST->ConIn->WaitForKey,
                &index
            );

            if (EFI_ERROR(
                uefi_call_wrapper(
                    ST->ConIn->ReadKeyStroke,
                    2,
                    ST->ConIn,
                    &key
                )
            ))
                continue;

            if (key.UnicodeChar == CHAR_CARRIAGE_RETURN) {
                Print(L"\r\n");
                break;
            }

            if (key.UnicodeChar == CHAR_BACKSPACE) {
                if (pos > 0) {
                    pos--;
                    input[pos] = L'\0';
                    Print(L"\b \b");
                }

                continue;
            }

            if (key.UnicodeChar >= L' ' &&
                pos < MAX_INPUT - 1) {

                input[pos++] = key.UnicodeChar;
                input[pos] = L'\0';

                Print(L"%c", key.UnicodeChar);
            }
        }

        CHAR16 *arg = input;

        while (*arg && *arg != L' ')
            arg++;

        if (*arg) {
            *arg++ = L'\0';

            while (*arg == L' ')
                arg++;
        }
        else {
            arg = NULL;
        }

        if (StrCmp(input, L"exit") == 0)
            return;

        else if (StrCmp(input, L"help") == 0)
            command_help();

        else if (StrCmp(input, L"ls") == 0)
            command_ls();

        else if (StrCmp(input, L"pwd") == 0)
            command_pwd();

        else if (StrCmp(input, L"cd") == 0)
            command_cd(arg);

        else if (StrCmp(input, L"create") == 0)
            command_create(arg);

        else if (StrCmp(input, L"read") == 0)
            command_read(arg);

        else if (StrCmp(input, L"echo") == 0)
            command_echo(arg);

        else if (StrCmp(input, L"run") == 0)
            command_run(arg);

        else if (StrCmp(input, L"settings") == 0)
            settings_menu();

        else if (StrCmp(input, L"reboot") == 0)
            command_reboot();

        else if (StrCmp(input, L"shutdown") == 0)
            command_shutdown();

        else if (input[0] == L'\0') {
        }

        else {
            print_line(
                L"Unknown command. Type 'help' for commands."
            );
        }
    }
}

static VOID main_menu(VOID) {
    UINTN choice = 0;
    EFI_INPUT_KEY key;

    CHAR16 *items[] = {
        L"Start System",
        L"Settings",
        L"EFI Shell",
        L"Reboot",
        L"Shutdown"
    };

    while (1) {
        clear_screen();

        Print(L"=== UltraZumerskayaOS ===\r\n\r\n");

        for (UINTN i = 0; i < 5; i++) {
            if (i == choice)
                Print(L" > %s\r\n", items[i]);
            else
                Print(L"   %s\r\n", items[i]);
        }

        Print(
            L"\r\nUse Up/Down arrows and Enter to select.\r\n"
        );

        {
            UINTN index;

            uefi_call_wrapper(
                BS->WaitForEvent,
                3,
                1,
                &ST->ConIn->WaitForKey,
                &index
            );
        }

        if (EFI_ERROR(
            uefi_call_wrapper(
                ST->ConIn->ReadKeyStroke,
                2,
                ST->ConIn,
                &key
            )
        ))
            continue;

        if (key.ScanCode == SCAN_UP)
            choice = (choice == 0) ? 4 : choice - 1;

        else if (key.ScanCode == SCAN_DOWN)
            choice = (choice + 1) % 5;

        else if (key.UnicodeChar == CHAR_CARRIAGE_RETURN) {
            switch (choice) {
                case 0:
                    clear_screen();

                    print_line(
                        L"Booting another operating system is not configured yet."
                    );

                    uefi_call_wrapper(
                        BS->Stall,
                        1,
                        1500000
                    );

                    break;

                case 1:
                    settings_menu();
                    break;

                case 2:
                    clear_screen();
                    command_shell();
                    break;

                case 3:
                    command_reboot();
                    break;

                case 4:
                    command_shutdown();
                    break;
            }
        }
    }
}

EFI_STATUS EFIAPI efi_main(
    EFI_HANDLE ImageHandle,
    EFI_SYSTEM_TABLE *SystemTable
) {
    EFI_STATUS status;

    InitializeLib(ImageHandle, SystemTable);

    status = init_filesystem(ImageHandle);

    if (EFI_ERROR(status)) {
        apply_colors();

        print_line(L"Error initializing the filesystem.");

        uefi_call_wrapper(
            BS->Stall,
            1,
            3000000
        );

        return status;
    }

    main_menu();

    return EFI_SUCCESS;
}
