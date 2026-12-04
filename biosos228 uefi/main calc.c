#include <efi.h>
#include <efilib.h>

#define LINE_SIZE 64

static void read_line(CHAR16 *buffer, UINTN max_chars)
{
    UINTN pos = 0;
    EFI_INPUT_KEY key;

    if (max_chars == 0)
        return;

    buffer[0] = L'\0';

    while (1) {
        EFI_STATUS status = uefi_call_wrapper(
            ST->ConIn->ReadKeyStroke, 2, ST->ConIn, &key
        );

        if (EFI_ERROR(status))
            continue;

        if (key.UnicodeChar == CHAR_CARRIAGE_RETURN) {
            Print(L"\r\n");
            buffer[pos] = L'\0';
            return;
        }

        if (key.UnicodeChar == CHAR_BACKSPACE) {
            if (pos > 0) {
                pos--;
                buffer[pos] = L'\0';
                Print(L"\b \b");
            }
            continue;
        }

        if (key.UnicodeChar >= L' ' && pos + 1 < max_chars) {
            buffer[pos++] = key.UnicodeChar;
            buffer[pos] = L'\0';
            Print(L"%c", key.UnicodeChar);
        }
    }
}

static BOOLEAN parse_int64(const CHAR16 *s, INT64 *out)
{
    UINTN i = 0;
    BOOLEAN negative = FALSE;
    UINT64 value = 0;
    UINT64 limit;

    if (s[i] == L'-') {
        negative = TRUE;
        i++;
    } else if (s[i] == L'+') {
        i++;
    }

    if (s[i] == L'\0')
        return FALSE;

    limit = negative ? 9223372036854775808ULL : 9223372036854775807ULL;

    for (; s[i] != L'\0'; i++) {
        UINTN digit;

        if (s[i] < L'0' || s[i] > L'9')
            return FALSE;

        digit = (UINTN)(s[i] - L'0');

        if (value > (limit - digit) / 10)
            return FALSE;

        value = value * 10 + digit;
    }

    if (negative) {
        if (value == 9223372036854775808ULL)
            *out = (INT64)(-9223372036854775807LL - 1);
        else
            *out = -(INT64)value;
    } else {
        *out = (INT64)value;
    }

    return TRUE;
}

static BOOLEAN ask_number(const CHAR16 *prompt, INT64 *number)
{
    CHAR16 line[LINE_SIZE];

    while (1) {
        Print(L"%s", prompt);
        read_line(line, LINE_SIZE);

        if (parse_int64(line, number))
            return TRUE;

        Print(L"Ошибка: введите целое число (например, -12 или 42).\r\n");
    }
}

EFI_STATUS EFIAPI efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
    INT64 a, b, result;
    CHAR16 line[LINE_SIZE];
    INT64 operation_value;
    UINTN operation;

    InitializeLib(ImageHandle, SystemTable);

    while (1) {
        uefi_call_wrapper(ST->ConOut->ClearScreen, 1, ST->ConOut);

        Print(L"================================\r\n");
        Print(L"          EFI КАЛЬКУЛЯТОР\r\n");
        Print(L"================================\r\n\r\n");

        if (!ask_number(L"Введите первое целое число: ", &a))
            continue;

        if (!ask_number(L"Введите второе целое число: ", &b))
            continue;

        Print(L"\r\nВыберите операцию:\r\n");
        Print(L"  1. Сложение (+)\r\n");
        Print(L"  2. Вычитание (-)\r\n");
        Print(L"  3. Умножение (*)\r\n");
        Print(L"  4. Деление (/)\r\n");
        Print(L"  5. Остаток от деления (%%)\r\n");
        Print(L"  0. Выход\r\n");
        Print(L"\r\nВаш выбор: ");

        read_line(line, LINE_SIZE);

        if (!parse_int64(line, &operation_value) || operation_value < 0 || operation_value > 5) {
            Print(L"Неверный выбор.\r\n");
            goto wait_and_continue;
        }
        operation = (UINTN)operation_value;

        switch (operation) {
        case 0:
            Print(L"Выход из калькулятора.\r\n");
            return EFI_SUCCESS;

        case 1:
            result = a + b;
            Print(L"\r\nРезультат: %ld + %ld = %ld\r\n", a, b, result);
            break;

        case 2:
            result = a - b;
            Print(L"\r\nРезультат: %ld - %ld = %ld\r\n", a, b, result);
            break;

        case 3:
            result = a * b;
            Print(L"\r\nРезультат: %ld * %ld = %ld\r\n", a, b, result);
            break;

        case 4:
            if (b == 0) {
                Print(L"\r\nОшибка: делить на ноль нельзя.\r\n");
            } else {
                Print(L"\r\nРезультат: %ld / %ld = %ld (целочисленное деление)\r\n",
                      a, b, a / b);
                Print(L"Остаток: %ld\r\n", a % b);
            }
            break;

        case 5:
            if (b == 0) {
                Print(L"\r\nОшибка: остаток от деления на ноль не определён.\r\n");
            } else {
                Print(L"\r\nРезультат: %ld %% %ld = %ld\r\n", a, b, a % b);
            }
            break;

        default:
            Print(L"Неизвестная операция.\r\n");
            break;
        }

wait_and_continue:
        Print(L"\r\nНажмите Enter, чтобы посчитать ещё раз, или Q для выхода: ");
        read_line(line, LINE_SIZE);
        if (line[0] == L'q' || line[0] == L'Q')
            return EFI_SUCCESS;
    }
}
