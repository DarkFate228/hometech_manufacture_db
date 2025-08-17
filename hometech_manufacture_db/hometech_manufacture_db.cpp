#include <FL/Fl.H>
#include <FL/Fl_Window.H>
#include <FL/Fl_Choice.H>
#include <FL/Fl_Input.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Group.H>
#include <FL/Fl_Table.H>
#include <FL/fl_draw.H>
#include <iostream>
#include <vector>
#include <string>
#include <pqxx/pqxx>
#include <fstream>
#include <locale>
#include <tuple>

// Вспомогательная функция для объединения строк вектором с разделителем
std::string join(const std::vector<std::string>&vec, const std::string & delimiter) {
    std::string result;
    for (size_t i = 0; i < vec.size(); ++i) {
        result += vec[i];
        if (i < vec.size() - 1)
            result += delimiter;
    }
    return result;
}

class ReportTable : public Fl_Table {
public:
    std::vector<std::vector<std::string>> data;
    std::vector<std::string> column_names;
    int selected_row = -1;
    std::string current_table_name;
    std::string id_column_name = "id";
    int id_column_index = 0;

    ReportTable(int X, int Y, int W, int H, const char* L = 0)
        : Fl_Table(X, Y, W, H, L)
    {
        rows(10);
        cols(3);
        col_width_all(100);
        row_height_all(25);

        // Настраиваем колбэк и момент вызова колбэка
        callback(table_callback, this);
        // FL_WHEN_RELEASE означает, что колбэк срабатывает при отпускании кнопки мыши
        when(FL_WHEN_RELEASE);

        end();
    }

    // Статическая функция-обёртка для колбэка
    static void table_callback(Fl_Widget* w, void* userdata) {
        ReportTable* table = static_cast<ReportTable*>(w);
        TableContext context = table->callback_context();

        if (context == CONTEXT_CELL) {
            // Пользователь кликнул по ячейке
            int R = table->callback_row();
            int C = table->callback_col();
            // Сохраняем выбранную строку и перерисовываем таблицу
            table->selected_row = R;
            table->redraw();
        }
    }

    // Убираем логику выбора из handle(int event), оставляем там только базовую обработку
    int handle(int event) override {
        return Fl_Table::handle(event);
    }

    void setData(const std::vector<std::vector<std::string>>& newData) {
        data = newData;
        if (!data.empty())
            rows(data.size());
        else
            rows(0);
        if (!data.empty())
            cols(data[0].size());
        else
            cols(0);
        redraw();
    }

    // Отрисовка ячейки таблицы
    void draw_cell(TableContext context, int R, int C, int X, int Y, int W, int H) override {
        if (context == CONTEXT_CELL) {
            // Выделяем цветом выбранную строку
            if (R == selected_row) {
                fl_draw_box(FL_THIN_UP_BOX, X, Y, W, H, FL_YELLOW);
            }
            else {
                fl_draw_box(FL_THIN_UP_BOX, X, Y, W, H, FL_WHITE);
            }
            fl_color(FL_BLACK);
            if (R < static_cast<int>(data.size()) && C < static_cast<int>(data[R].size())) {
                fl_draw(data[R][C].c_str(), X + 5, Y + 15);
            }
        }
    }
};

// Класс нового окна для редактирования данных
class DataEditWindow : public Fl_Window {
public:
    Fl_Choice* tableChoice;
    ReportTable* dataTable;
    Fl_Button* addButton;
    Fl_Button* editButton;
    Fl_Button* deleteButton;
    // Список исходных таблиц и их атрибутов (для выбора)
    std::vector<std::string> tableList = {
        "contractors",      // contractors (contractor_id, name, type)
        "employees",        // employees (employee_id, first_name, last_name, position, salary_rate, hire_date, termination_date)
        "production_costs", // production_costs (cost_id, production_id, material_id, quantity)
        "production",       // production (production_id, production_date, product_id, quantity)
        "products",         // products (product_id, name, product_type_id, unit, selling_price)
        "raw_materials",    // raw_materials (material_id, name, unit, unit_price)
        "product_types",    // product_types (product_type_id, name)
        "salaries",         // salaries (salary_id, employee_id, calculation_date, total_amount)
        "sales"             // sales (sale_id, sale_date, client_id, product_id, quantity, unit_price)
    };

    DataEditWindow(int W, int H, const char* L = u8"Редактирование данных") : Fl_Window(W, H, L) {
        begin();
        // Выпадающее меню для выбора таблицы
        tableChoice = new Fl_Choice(150, 20, 170, 25, u8"Выберите таблицу:");
        for (size_t i = 0; i < tableList.size(); ++i) {
            tableChoice->add(tableList[i].c_str());
        }
        tableChoice->callback(tableChoiceCallback, this);

        // Таблица для отображения данных выбранной таблицы
        dataTable = new ReportTable(20, 60, W - 40, H - 140);
        // Кнопки редактирования, добавления и удаления
        addButton = new Fl_Button(20, H - 60, 100, 30, u8"Добавить");
        addButton->callback(addRecordCallback, this);
        editButton = new Fl_Button(140, H - 60, 100, 30, u8"Редактировать");
        editButton->callback(editRecordCallback, this);
        deleteButton = new Fl_Button(260, H - 60, 100, 30, u8"Удалить");
        deleteButton->callback(deleteRecordCallback, this);
        end();
        show();
        // Загружаем данные для первой таблицы по умолчанию
        loadTableData(0);
    }

    // Callback при выборе таблицы из списка
    static void tableChoiceCallback(Fl_Widget* w, void* data) {
        DataEditWindow* win = static_cast<DataEditWindow*>(data);
        int idx = win->tableChoice->value();
        win->loadTableData(idx);
    }

    // Функция загрузки данных из выбранной таблицы
    void loadTableData(int index) {
        if (index < 0 || index >= static_cast<int>(tableList.size())) return;
        std::string tbl = tableList[index];
        dataTable->current_table_name = tbl;
        std::string query = "SELECT * FROM " + tbl;
        try {
            pqxx::connection conn("dbname=hometech_manufacture_db user=postgres password=qwerty1234567890 host=localhost port=5432");
            conn.set_client_encoding("UTF8");
            pqxx::work txn(conn);
            pqxx::result res = txn.exec(query);
            std::vector<std::vector<std::string>> tableData;
            if (!res.empty()) {
                std::vector<std::string> headers;
                for (const auto& field : res[0]) {
                    headers.push_back(field.name());
                }
                tableData.push_back(headers);
                for (const auto& row : res) {
                    std::vector<std::string> rowData;
                    for (const auto& field : row) {
                        rowData.push_back(field.c_str());
                    }
                    tableData.push_back(rowData);
                }
            }
            dataTable->column_names = tableData.empty() ? std::vector<std::string>() : tableData[0];
            dataTable->setData(tableData);
        }
        catch (const std::exception& e) {
            std::cerr << "Ошибка загрузки данных из " << tbl << ": " << e.what() << std::endl;
        }
    }

    // Функция показа диалога для добавления/редактирования записи
    // Функция-помощник для получения имени первичного ключа для таблицы
    std::string getPrimaryKeyName(const std::string& table) {
        if (table == "contractors") return "contractor_id";
        else if (table == "employees") return "employee_id";
        else if (table == "production_costs") return "cost_id";
        else if (table == "production") return "production_id";
        else if (table == "products") return "product_id";
        else if (table == "raw_materials") return "material_id";
        else if (table == "product_types") return "product_type_id";
        else if (table == "salaries") return "salary_id";
        else if (table == "sales") return "sale_id";
        else return "id"; // запасной вариант
    }

    void show_edit_dialog(bool is_new) {
        // Если не заполнен список столбцов, берем его из первой строки (заголовки)
        if (dataTable->column_names.empty() && !dataTable->data.empty()) {
            dataTable->column_names = dataTable->data.front();
        }
        std::string tbl = dataTable->current_table_name;
        // Определяем имя первичного ключа для текущей таблицы
        dataTable->id_column_name = getPrimaryKeyName(tbl);

        const std::vector<std::string>& fields = dataTable->column_names;

        // Создаем окно редактирования
        Fl_Window* win = new Fl_Window(400, 40 + fields.size() * 50, is_new ? u8"Добавить запись" : u8"Редактировать запись");
        std::vector<Fl_Input*> inputs;
        for (size_t i = 0; i < fields.size(); ++i) {
            Fl_Input* inp = new Fl_Input(120, 10 + i * 50, 250, 30, fields[i].c_str());
            if (!is_new && dataTable->selected_row > 0 && dataTable->selected_row < static_cast<int>(dataTable->data.size())) {
                // Первая строка – заголовки, данные начинаются со второй строки
                inp->value(dataTable->data[dataTable->selected_row][i].c_str());
            }
            inputs.push_back(inp);
        }

        Fl_Button* btn = new Fl_Button(150, 10 + fields.size() * 50, 100, 30, u8"Сохранить");
        btn->callback([](Fl_Widget* w, void* data) {
            auto ctx = static_cast<std::tuple<DataEditWindow*, bool, Fl_Window*, std::vector<Fl_Input*>>*>(data);
            DataEditWindow* winPtr = std::get<0>(*ctx);
            bool is_new = std::get<1>(*ctx);
            Fl_Window* dlg = std::get<2>(*ctx);
            std::vector<Fl_Input*> inputs = std::get<3>(*ctx);
            try {
                pqxx::connection conn("dbname=hometech_manufacture_db user=postgres password=qwerty1234567890 host=localhost port=5432");
                conn.set_client_encoding("UTF8");
                pqxx::work txn(conn);
                std::string query;
                std::vector<std::string> values;
                // Экранируем значения из полей ввода
                for (auto* inp : inputs) {
                    values.push_back(txn.esc(inp->value()));
                }
                if (is_new) {
                    std::vector<std::string> quotedColumns;
                    for (const auto& col : winPtr->dataTable->column_names) {
                        quotedColumns.push_back("\"" + col + "\"");
                    }
                    // Форматируем значения: если строка пустая, вставляем NULL, иначе - значение в кавычках
                    std::vector<std::string> formattedValues;
                    for (const auto& val : values) {
                        formattedValues.push_back(val.empty() ? "NULL" : ("'" + val + "'"));
                    }
                    query = "INSERT INTO " + winPtr->dataTable->current_table_name +
                        " (" + join(quotedColumns, ", ") + ") VALUES (" +
                        join(formattedValues, ", ") + ")";
                }
                else {
                    // Получаем значение первичного ключа из выбранной строки
                    std::string id = winPtr->dataTable->data[winPtr->dataTable->selected_row][winPtr->dataTable->id_column_index];
                    std::vector<std::string> updates;
                    // Формируем список обновляемых столбцов с оборачиванием имен в двойные кавычки
                    for (size_t i = 0; i < values.size(); ++i) {
                        std::string formatted = values[i].empty() ? "NULL" : ("'" + values[i] + "'");
                        updates.push_back("\"" + winPtr->dataTable->column_names[i] + "\" = " + formatted);
                    }
                    query = "UPDATE " + winPtr->dataTable->current_table_name +
                        " SET " + join(updates, ", ") +
                        " WHERE \"" + winPtr->dataTable->id_column_name + "\" = '" + id + "'";
                }
                txn.exec(query);
                txn.commit();
                // Обновляем данные после изменений
                int idx = winPtr->tableChoice->value();
                winPtr->loadTableData(idx);
                dlg->hide();
            }
            catch (const std::exception& e) {
                std::cerr << "Ошибка сохранения: " << e.what() << std::endl;
            }
            delete ctx;
            }, new std::tuple<DataEditWindow*, bool, Fl_Window*, std::vector<Fl_Input*>>(this, is_new, win, inputs));
        win->end();
        win->show();
    }

    // Callback для добавления записи
    static void addRecordCallback(Fl_Widget* w, void* data) {
        DataEditWindow* win = static_cast<DataEditWindow*>(data);
        win->show_edit_dialog(true);
    }

    // Callback для редактирования записи
    static void editRecordCallback(Fl_Widget* w, void* data) {
        DataEditWindow* win = static_cast<DataEditWindow*>(data);
        if (win->dataTable->selected_row <= 0) return; // не выбран или выделена строка заголовков
        win->show_edit_dialog(false);
    }

    // Callback для удаления записи
    static void deleteRecordCallback(Fl_Widget* w, void* data) {
        auto ctx = static_cast<DataEditWindow*>(data); //static_cast<std::tuple<DataEditWindow*, bool, Fl_Window*, std::vector<Fl_Input*>>*>(data);
        DataEditWindow* win = static_cast<DataEditWindow*>(data);
        //DataEditWindow* winPtr = std::get<0>(*ctx);
        if (win->dataTable->selected_row <= 0) return;
        try {
            pqxx::connection conn("dbname=hometech_manufacture_db user=postgres password=qwerty1234567890 host=localhost port=5432");
            conn.set_client_encoding("UTF8");
            pqxx::work txn(conn);
            std::string id = win->dataTable->data[win->dataTable->selected_row][win->dataTable->id_column_index];
            std::string query = "DELETE FROM " + win->dataTable->current_table_name +
                " WHERE \"" + win->dataTable->id_column_name + "\" = " + id;
            txn.exec(query);
            txn.commit();
            int idx = win->tableChoice->value();
            win->loadTableData(idx);
        }
        catch (const std::exception& e) {
            std::cerr << "Ошибка удаления: " << e.what() << std::endl;
        }
    }
};// Класс таблицы для отображения данных с улучшенным выделением строки


// Класс главного окна отчётов
class ReportApp {
public:
    Fl_Window* window;
    Fl_Choice* reportChoice;
    Fl_Group* inputGroup;
    Fl_Input* startDateInput;
    Fl_Input* endDateInput;
    Fl_Button* showReportButton;
    ReportTable* resultTable;
    // Новая кнопка для перехода в режим редактирования данных
    Fl_Button* editDataButton;
    Fl_Button* exportButton;

    ReportApp() {
        window = new Fl_Window(800, 600, u8"Report Viewer");

        // Выбор отчёта
        reportChoice = new Fl_Choice(150, 20, 200, 25, u8"Выберите отчёт:");
        reportChoice->add(u8"Объём производства");                 // 0
        reportChoice->add(u8"Объём реализации");                   // 1
        reportChoice->add(u8"Объём производства по номенклатуре"); // 2
        reportChoice->add(u8"Объём реализации по номенклатуре");   // 3
        reportChoice->add(u8"Объём затрат по периодам");           // 4
        reportChoice->add(u8"Объём затрат по видам");              // 5
        reportChoice->add(u8"Зарплата");                           // 6
        reportChoice->add(u8"Ассортимент");                        // 7
        reportChoice->add(u8"Штат сотрудников");                   // 8
        reportChoice->add(u8"Контрагенты");                        // 9
        reportChoice->add(u8"Типы техники");                       // 10
        reportChoice->add(u8"Покупатели");                         // 11
        reportChoice->callback(reportChoiceCallback, this);

        // Группа ввода – для отчётов с датами или ID
        inputGroup = new Fl_Group(50, 60, 300, 100);
        startDateInput = new Fl_Input(150, 70, 200, 25, u8"Начало периода:");
        endDateInput = new Fl_Input(150, 100, 200, 25, u8"Конец периода:");
        inputGroup->end();

        // Кнопка для показа отчёта
        showReportButton = new Fl_Button(150, 180, 100, 30, u8"Показать отчёт");
        showReportButton->callback(showReportCallback, this);

        // Таблица для отображения результатов отчёта
        resultTable = new ReportTable(50, 220, 700, 250);

        // Кнопка экспорта данных
        exportButton = new Fl_Button(50, 500, 100, 30, u8"Экспорт");
        exportButton->callback(exportCallback, this);

        // Новая кнопка «Изменить данные» вместо отдельных кнопок редактирования/добавления/удаления
        editDataButton = new Fl_Button(600, 500, 150, 30, u8"Изменить данные");
        editDataButton->callback(editDataCallback, this);

        window->end();
    }

    // Callback для изменения видимости группы ввода в зависимости от выбранного отчёта
    static void reportChoiceCallback(Fl_Widget* w, void* data) {
        ReportApp* app = static_cast<ReportApp*>(data);
        int choice = app->reportChoice->value();

        app->startDateInput->label(u8"Начало периода:");
        app->endDateInput->show();

        if (choice == 0 || choice == 1 || choice == 4) {
            app->inputGroup->show();
        }
        else if (choice == 2 || choice == 3) {
            app->startDateInput->label(u8"Введите ID:");
            app->endDateInput->hide();
            app->inputGroup->show();
        }
        else if (choice == 5) {
            app->startDateInput->label(u8"Введите наименование:");
            app->endDateInput->hide();
            app->inputGroup->show();
        }
        else {
            app->inputGroup->hide();
        }
        app->window->redraw();
    }

    // Callback для выполнения запроса и вывода результата в таблицу
    static void showReportCallback(Fl_Widget* w, void* data) {
        ReportApp* app = static_cast<ReportApp*>(data);
        int choice = app->reportChoice->value();
        std::string query;
        app->startDateInput->label(u8"Начало периода:");
        app->startDateInput->show();
        app->endDateInput->show();

        std::string filterValue = app->startDateInput->value();
        std::string endDate = app->endDateInput->value();

        auto addFilter = [&](std::string& query, const std::string& column) {
            std::string clause = (query.find("WHERE") != std::string::npos) ? " AND " : " WHERE ";
            if (!filterValue.empty() && !endDate.empty()) {
                query += clause + column + " BETWEEN '" + filterValue + "' AND '" + endDate + "'";
            }
            else if (!filterValue.empty()) {
                query += clause + column + " = '" + filterValue + "'";
            }
            };

        switch (choice) {
        case 0:
            query = u8"SELECT p.production_date AS Дата_производства, pr.name AS Продукт, p.quantity AS Количество "
                u8"FROM production p JOIN products pr ON p.product_id = pr.product_id";
            addFilter(query, "p.production_date");
            break;
        case 1:
            query = u8"SELECT s.sale_date AS Дата_реализации, pr.name AS Продукт, s.quantity AS Количество "
                u8"FROM sales s JOIN products pr ON s.product_id = pr.product_id";
            addFilter(query, "s.sale_date");
            break;
        case 2:
            query = u8"SELECT pr.name AS Продукт, SUM(p.quantity) AS Количество "
                u8"FROM production p JOIN products pr ON p.product_id = pr.product_id";
            addFilter(query, "p.product_id");
            query += u8" GROUP BY pr.name";
            break;
        case 3:
            query = u8"SELECT pr.name AS Продукт, SUM(s.quantity) AS Количество "
                u8"FROM sales s JOIN products pr ON s.product_id = pr.product_id";
            addFilter(query, "s.product_id");
            query += u8" GROUP BY pr.name";
            break;
        case 4:
            query = u8"SELECT p.production_date AS Дата_производства, rm.name AS Сырьё, SUM(pc.quantity) AS Количество "
                u8"FROM production_costs pc JOIN raw_materials rm ON pc.material_id = rm.material_id "
                u8"JOIN production p ON pc.production_id = p.production_id";
            addFilter(query, "p.production_date");
            query += u8" GROUP BY p.production_date, rm.name";
            break;
        case 5:
            query = u8"SELECT rm.name AS Сырьё, SUM(pc.quantity) AS Количество "
                u8"FROM production_costs pc JOIN raw_materials rm ON pc.material_id = rm.material_id";
            if (!filterValue.empty()) {
                query += u8" WHERE rm.name = '" + filterValue + "'";
            }
            query += " GROUP BY rm.name";
            break;
        case 6:
            query = u8"SELECT e.first_name AS имя, e.last_name AS фамилия, s.calculation_date AS дата_расчёта, s.total_amount AS сумма_выплат "
                u8"FROM salaries s JOIN employees e ON s.employee_id = e.employee_id";
            addFilter(query, "s.calculation_date");
            break;
        case 7:
            query = u8"SELECT name AS Продукт, unit AS Единица_измерения, selling_price AS Цена FROM products";
            break;
        case 8:
            query = u8"SELECT first_name AS Имя, last_name AS Фамилия, position AS Должность, "
                u8"salary_rate AS Ставка, hire_date AS Дата_найма, termination_date AS Дата_увольнения FROM employees";
            break;
        case 9:
            query = u8"SELECT name AS Наименование, type AS Тип FROM contractors";
            break;
        case 10:
            query = u8"SELECT name AS Тип_техники FROM product_types";
            break;
        case 11:
            query = u8"SELECT DISTINCT c.name AS Покупатель FROM sales s JOIN contractors c ON s.client_id = c.contractor_id";
            break;
        default:
            query = "";
        }

        std::cout << "Executing query: " << query << std::endl;
        if (query.empty()) return;

        try {
            pqxx::connection conn("dbname=hometech_manufacture_db user=postgres password=qwerty1234567890 host=localhost port=5432");
            conn.set_client_encoding("UTF8");
            pqxx::work txn(conn);
            pqxx::result res = txn.exec(query);

            std::vector<std::vector<std::string>> tableData;
            if (!res.empty()) {
                std::vector<std::string> headers;
                for (const auto& field : res[0]) {
                    headers.push_back(field.name());
                }
                tableData.push_back(headers);
                for (const auto& row : res) {
                    std::vector<std::string> rowData;
                    for (const auto& field : row) {
                        rowData.push_back(field.c_str());
                    }
                    tableData.push_back(rowData);
                }
            }
            app->resultTable->setData(tableData);
        }
        catch (const std::exception& e) {
            std::cerr << "Database error: " << e.what() << std::endl;
        }
    }

    // Callback для экспорта данных в CSV
    static void exportCallback(Fl_Widget* w, void* data) {
        ReportApp* app = static_cast<ReportApp*>(data);
        std::ofstream file("export.csv", std::ios::out | std::ios::binary);
        if (!file.is_open()) {
            std::cerr << "Не удалось открыть файл для экспорта." << std::endl;
            return;
        }
        file << "\xEF\xBB\xBF";
        for (const auto& row : app->resultTable->data) {
            for (size_t i = 0; i < row.size(); ++i) {
                file << row[i]; if (i < row.size() - 1)
                    file << ",";
            }
            file << "\n";
        }
        file.close();
        std::cout << "Данные экспортированы в export.csv" << std::endl;
    }

    // Callback для открытия окна редактирования данных
    static void editDataCallback(Fl_Widget* w, void* data) {
        ReportApp* app = static_cast<ReportApp*>(data);
        // Открываем новое окно для редактирования данных
        // (Класс DataEditWindow определён ниже)
        new class DataEditWindow(600, 500, u8"Редактирование данных");
    }

    void run() {
        window->show();
        Fl::run();
    }
};

int main() {
    // Устанавливаем локаль для корректного отображения русских символов
    std::setlocale(LC_ALL, "rus");
    ReportApp app;
    app.run();
    return 0;
}
