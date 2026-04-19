#include "../include/allocator_red_black_tree.h"
#include <stdexcept>
#include <cstring>


void*& allocator_red_black_tree::get_left(void* node) {
    return reinterpret_cast<free_block_header*>(node)->left;
}
void*& allocator_red_black_tree::get_right(void* node) {
    return reinterpret_cast<free_block_header*>(node)->right;
}
void*& allocator_red_black_tree::get_tree_parent(void* node) {
    return reinterpret_cast<free_block_header*>(node)->tree_parent;
}
void*& allocator_red_black_tree::get_forward(void* node) {
    return reinterpret_cast<occupied_block_header*>(node)->forward;
}
void*& allocator_red_black_tree::get_back(void* node) {
    return reinterpret_cast<occupied_block_header*>(node)->back;
}
void*& allocator_red_black_tree::get_allocator_ptr(void* node) {
    return reinterpret_cast<occupied_block_header*>(node)->allocator_ptr;
}
void allocator_red_black_tree::set_color(void* node, block_color color) {
    reinterpret_cast<block_data*>(node)->color = color;
}
allocator_red_black_tree::block_color allocator_red_black_tree::get_color(void* node) {
    return reinterpret_cast<block_data*>(node)->color;
}
bool allocator_red_black_tree::is_occupied(void* node) {
    return reinterpret_cast<block_data*>(node)->occupied;
}
void allocator_red_black_tree::set_occupied(void* node, bool occupied) {
    reinterpret_cast<block_data*>(node)->occupied = occupied;
}

void*& allocator_red_black_tree::get_allocator_root() {
    return get_global_meta()->root;
}
allocator_red_black_tree::GlobalMetadata* allocator_red_black_tree::get_global_meta() const {
    return reinterpret_cast<GlobalMetadata*>(_trusted_memory);
}
allocator_red_black_tree::logger_t* allocator_red_black_tree::get_logger() const {
    return get_global_meta()->log;
}
std::pmr::memory_resource* allocator_red_black_tree::get_parent_allocator() const {
    return get_global_meta()->parent_alloc;
}
std::mutex& allocator_red_black_tree::get_mutex() const {
    return get_global_meta()->mtx;
}
size_t allocator_red_black_tree::get_allocator_size() const {
    return get_global_meta()->total_size;
}
allocator_with_fit_mode::fit_mode& allocator_red_black_tree::get_fit_mode() {
    return get_global_meta()->mode;
}

size_t allocator_red_black_tree::get_block_size(void* node) const {
    void* next = get_forward(node);
    size_t total_block_size;
    if (next != nullptr) {
        total_block_size = static_cast<char*>(next) - static_cast<char*>(node);
    } else {
        total_block_size = (static_cast<char*>(_trusted_memory) + get_allocator_size()) - static_cast<char*>(node);
    }
    return total_block_size - occupied_block_metadata_size;
}

void* allocator_red_black_tree::get_payload_ptr(void* node) const {
    return static_cast<char*>(node) + occupied_block_metadata_size;
}

void* allocator_red_black_tree::get_block_from_payload(void* payload) const {
    return static_cast<char*>(payload) - occupied_block_metadata_size;
}

void* allocator_red_black_tree::get_grandparent(void* node) {
    void* p = get_tree_parent(node);
    return (p == nullptr) ? nullptr : get_tree_parent(p);
}
void* allocator_red_black_tree::get_uncle(void* node) {
    void* g = get_grandparent(node);
    if (g == nullptr) {
        return nullptr;
    }
    if (get_tree_parent(node) == get_left(g))
    {
        return get_right(g);
    }
    return get_left(g);
}
bool allocator_red_black_tree::is_black(void* node) {
    if (node == nullptr) return true;
    return get_color(node) == block_color::BLACK;
}
bool allocator_red_black_tree::is_red(void* node) {
    return !is_black(node);
}

void allocator_red_black_tree::rotate_left(void* node) {
    void* y = get_right(node);
    get_right(node) = get_left(y);
    if (get_left(y) != nullptr) {
        get_tree_parent(get_left(y)) = node;
    }
    void* parent = get_tree_parent(node);
    get_tree_parent(y) = parent;

    if (parent == nullptr) {
        get_allocator_root() = y;
    }
    else if (node == get_left(parent)) {
        get_left(parent) = y;
    }
    else {
        get_right(parent) = y;
    }
    get_left(y) = node;
    get_tree_parent(node) = y;
}

void allocator_red_black_tree::rotate_right(void* node) {
    void* y = get_left(node);
    get_left(node) = get_right(y);
    if (get_right(y) != nullptr) {
        get_tree_parent(get_right(y)) = node;
    }

    void* parent = get_tree_parent(node);
    get_tree_parent(y) = parent;

    if (parent == nullptr) {
        get_allocator_root() = y;
    }
    else if (node == get_left(parent)) {
        get_left(parent) = y;
    }
    else {
        get_right(parent) = y;
    }
    get_right(y) = node;
    get_tree_parent(node) = y;
}

void allocator_red_black_tree::insert_fixup(void* node) {
    while (node != get_allocator_root() && is_red(get_tree_parent(node))) {
        void* parent = get_tree_parent(node);
        void* grandparent = get_tree_parent(parent);
        // Отец — левый ребенок
        if (parent == get_left(grandparent)) {
            void* uncle = get_right(grandparent);
            if (is_red(uncle)) { // Дядя тоже красный (просто перекрашиваем)
                set_color(parent, block_color::BLACK);
                set_color(uncle, block_color::BLACK);
                set_color(grandparent, block_color::RED);
                node = grandparent; // Идем проверять дедушку
            } else {
                //  Дядя черный, а узел - правый ребенок (нужен малый поворот)
                if (node == get_right(parent)) {
                    node = parent;
                    rotate_left(node);
                    parent = get_tree_parent(node);
                    grandparent = get_tree_parent(parent);
                }
                // Дядя черный, узел - левый (большой поворот / перекраска + поворот)
                set_color(parent, block_color::BLACK);
                set_color(grandparent, block_color::RED);
                rotate_right(grandparent);
            }
        } else { // Отец — правый ребенок
            void* uncle = get_left(grandparent);
            if (is_red(uncle)) { // Дядя тоже красный (просто перекрашиваем)
                set_color(parent, block_color::BLACK);
                set_color(uncle, block_color::BLACK);
                set_color(grandparent, block_color::RED);
                node = grandparent;
            } else { //  Дядя черный, а узел - левый ребенок (нужен малый поворот)
                if (node == get_left(parent)) {
                    node = parent;
                    rotate_right(node);
                    parent = get_tree_parent(node);
                    grandparent = get_tree_parent(parent);
                }
                // Дядя черный, узел - левый (большой поворот / перекраска + поворот)
                set_color(parent, block_color::BLACK);
                set_color(grandparent, block_color::RED);
                rotate_left(grandparent);
            }
        }
    }
    set_color(get_allocator_root(), block_color::BLACK);
}

void allocator_red_black_tree::remove_fixup(void* node, void* parent) {
    while (node != get_allocator_root() && is_black(node)) {
        if (node == get_right(parent)) {
            void* sibling = get_left(parent);

            // Случай 1: Брат красный
            if (is_red(sibling)) {
                set_color(sibling, block_color::BLACK);
                set_color(parent, block_color::RED);
                rotate_right(parent);
                sibling = get_left(parent);
            }

            // Случай 2: Брат черный и оба его ребенка черные
            if (is_black(get_left(sibling)) && is_black(get_right(sibling))) {
                set_color(sibling, block_color::RED);
                node = parent;
                parent = get_tree_parent(node);
            } else {
                // Случай 3: Левый сын (брат) черный, а его правый ребенок красный
                if (is_black(get_left(sibling))) {
                    set_color(get_right(sibling), block_color::BLACK);
                    set_color(sibling, block_color::RED);
                    rotate_left(sibling);
                    sibling = get_left(parent);
                }
                // Случай 4: Брат черный и его левый ребенок красный
                set_color(sibling, get_color(parent));
                set_color(parent, block_color::BLACK);
                if (get_left(sibling) != nullptr) {
                    set_color(get_left(sibling), block_color::BLACK);
                }
                rotate_right(parent);
                node = get_allocator_root();
            }
        } else { // node == parent.Left
            void* sibling = get_right(parent);
            if (is_red(sibling)) {
                set_color(sibling, block_color::BLACK);
                set_color(parent, block_color::RED);
                rotate_left(parent);
                sibling = get_right(parent);
            }
            if (is_black(get_right(sibling)) && is_black(get_left(sibling))) {
                set_color(sibling, block_color::RED);
                node = parent;
                parent = get_tree_parent(node);
            } else {
                if (is_black(get_right(sibling))) {
                    set_color(get_left(sibling), block_color::BLACK);
                    set_color(sibling, block_color::RED);
                    rotate_right(sibling);
                    sibling = get_right(parent);
                }
                set_color(sibling, get_color(parent));
                set_color(parent, block_color::BLACK);
                if (get_right(sibling) != nullptr) set_color(get_right(sibling), block_color::BLACK);
                rotate_left(parent);
                node = get_allocator_root();
            }
        }
    }
    if (node != nullptr) set_color(node, block_color::BLACK);
}


void* allocator_red_black_tree::find_best_fit(size_t size)
{
    void* current = get_allocator_root();
    void* best = nullptr;
    while (current != nullptr) {
        if (get_block_size(current) >= size) {
            best = current;
            current = get_left(current);
        }
        else {
            current = get_right(current);
        }
    }
    return best;
}

void* allocator_red_black_tree::find_first_fit(size_t size)
{
    return find_best_fit(size);
}

void* allocator_red_black_tree::find_worst_fit(size_t size)
{
    void* current = get_allocator_root();
    if (current == nullptr) {
        return nullptr;
    }
    while (get_right(current) != nullptr) {
        current = get_right(current);
    }
    if (get_block_size(current) >= size) {
        return current;
    }

    return nullptr;
}


void allocator_red_black_tree::insert(void* block)
{
    void* parent = nullptr;
    void* current = get_allocator_root();
    size_t size = get_block_size(block);

    while (current != nullptr) {
        parent = current;
        if (size < get_block_size(current)) {
            current = get_left(current);
        }
        else {
            current = get_right(current);
        }
    }

    get_tree_parent(block) = parent;

    if (parent == nullptr) {
        get_allocator_root() = block;
    }
    else if (size < get_block_size(parent)) {
        get_left(parent) = block;
    }
    else {
        get_right(parent) = block;
    }

    get_left(block) = nullptr;
    get_right(block) = nullptr;
    set_color(block, block_color::RED);
    insert_fixup(block);
}

void allocator_red_black_tree::transplant(void* u, void* v) {
    void* parent = get_tree_parent(u);
    if (parent == nullptr) {
        get_allocator_root() = v;
    }
    else if (u == get_left(parent)) {
        get_left(parent) = v;
    }
    else {
        get_right(parent) = v;
    }
    if (v != nullptr) {
        get_tree_parent(v) = parent;
    }
}

void allocator_red_black_tree::remove(void* z) {
    void* y = z;
    void* x = nullptr;
    void* x_parent = nullptr;
    block_color original_color = get_color(y);

    if (get_left(z) == nullptr) {
        x = get_right(z);
        x_parent = get_tree_parent(z);
        transplant(z, x);
    } else if (get_right(z) == nullptr) {
        x = get_left(z);
        x_parent = get_tree_parent(z);
        transplant(z, x);
    } else {
        y = get_right(z);
        while (get_left(y) != nullptr) y = get_left(y);
        original_color = get_color(y);
        x = get_right(y);

        if (get_tree_parent(y) == z) {
            x_parent = y;
        }
        else {
            x_parent = get_tree_parent(y);
            transplant(y, get_right(y));
            get_right(y) = get_right(z);
            get_tree_parent(get_right(y)) = y;
        }
        transplant(z, y);
        get_left(y) = get_left(z);
        get_tree_parent(get_left(y)) = y;
        set_color(y, get_color(z));
    }

    if (original_color == block_color::BLACK) {
        remove_fixup(x, x_parent);
    }
}

allocator_red_black_tree::allocator_red_black_tree(
    size_t space_size,
    std::pmr::memory_resource* parent,
    allocator_with_fit_mode::fit_mode mode)
{
    if (parent == nullptr) {
        parent = std::pmr::get_default_resource();
    }

    if (space_size < free_block_metadata_size) {
        throw std::bad_alloc();
    }

    size_t overhead = allocator_metadata_size + (10 * free_block_metadata_size);
    size_t full_size = space_size + overhead;
    _trusted_memory = parent->allocate(full_size);
    auto* meta = new (_trusted_memory) GlobalMetadata();
    meta->log = nullptr;
    meta->total_size = full_size;
    meta->mode = mode;
    meta->parent_alloc = parent;
    void* first = static_cast<char*>(_trusted_memory) + allocator_metadata_size;
    auto* block = reinterpret_cast<free_block_header*>(first);
    block->data.occupied = false;
    block->data.color = block_color::BLACK;
    block->back = block->forward = block->left = block->right = block->tree_parent = nullptr;
    meta->root = first;
}

allocator_red_black_tree::~allocator_red_black_tree() {
    if (_trusted_memory == nullptr) {
        return;
    }
    auto* meta = get_global_meta();
    auto* parent = meta->parent_alloc;
    size_t size = meta->total_size;
    meta->~GlobalMetadata();
    if (parent != nullptr) {
        parent->deallocate(_trusted_memory, size);
    }
    _trusted_memory = nullptr;
}

allocator_red_black_tree::allocator_red_black_tree(allocator_red_black_tree const &other) 
    : smart_mem_resource(other),
    allocator_test_utils(other),
    allocator_with_fit_mode(other)
{
    if (other._trusted_memory == nullptr) {
        _trusted_memory = nullptr;
        return;
    }

    std::lock_guard<std::mutex> lock(other.get_mutex());

    auto* other_meta = other.get_global_meta();
    _trusted_memory = other_meta->parent_alloc->allocate(other_meta->total_size);
    if (_trusted_memory == nullptr) {
        throw std::bad_alloc();
    }

    std::memcpy(_trusted_memory, other._trusted_memory, other_meta->total_size);

    //смещение 
    ptrdiff_t delta = static_cast<char*>(_trusted_memory) - static_cast<char*>(other._trusted_memory);

    auto* meta = get_global_meta();
    if (meta->root) {
        meta->root = static_cast<char*>(meta->root) + delta;
    }
    new (&meta->mtx) std::mutex();

    for (auto it = begin(); it != end(); ++it) {
        void* b = *it;
        if (get_forward(b)) {
            get_forward(b) = static_cast<char*>(get_forward(b)) + delta;
        }
        if (get_back(b)) {
            get_back(b) = static_cast<char*>(get_back(b)) + delta;
        }

        if (is_occupied(b)) {
            get_allocator_ptr(b) = this;
        }
        else {
            if (get_left(b)) {
                get_left(b) = static_cast<char*>(get_left(b)) + delta;
            }
            if (get_right(b)) {
                get_right(b) = static_cast<char*>(get_right(b)) + delta;
            }
            if (get_tree_parent(b)) {
                get_tree_parent(b) = static_cast<char*>(get_tree_parent(b)) + delta;
            }
        }
    }
}

allocator_red_black_tree& allocator_red_black_tree::operator=(allocator_red_black_tree const &other)
{
    if (this == &other) {
        return *this;
    }

    this->~allocator_red_black_tree();
    new (this) allocator_red_black_tree(other);
    return *this;
}

allocator_red_black_tree::allocator_red_black_tree(
    allocator_red_black_tree &&other) noexcept
    : smart_mem_resource(std::move(other)),
      allocator_test_utils(std::move(other)),
      allocator_with_fit_mode(std::move(other))
{
    if (other._trusted_memory == nullptr) {
        _trusted_memory = nullptr;
        return;
    }

    _trusted_memory = other._trusted_memory;
    other._trusted_memory = nullptr;
}

allocator_red_black_tree &allocator_red_black_tree::operator=(
    allocator_red_black_tree &&other) noexcept
{
    if (this == &other) {
        return *this;
    }

    if (_trusted_memory != nullptr) {
        auto* meta = get_global_meta();
        auto* parent = reinterpret_cast<std::pmr::memory_resource*>(meta->parent_alloc);
        size_t total_size = meta->total_size;
        meta->~GlobalMetadata();

        if (parent != nullptr) {
            parent->deallocate(_trusted_memory, total_size);
        }
    }

    _trusted_memory = other._trusted_memory;
    other._trusted_memory = nullptr;

    return *this;
}

[[nodiscard]] void *allocator_red_black_tree::do_allocate_sm(
    size_t size)
{
    std::lock_guard<std::mutex> lock(get_mutex());
    size_t needed_size = size + occupied_block_metadata_size;
    if (needed_size % 8 != 0) {
        needed_size += 8 - (needed_size % 8);
    }
    if (needed_size < free_block_metadata_size) {
        needed_size = free_block_metadata_size;
    }
    void* target_block = nullptr;
    auto mode = get_fit_mode();
    if (mode == allocator_with_fit_mode::fit_mode::first_fit) {
        target_block = find_first_fit(needed_size);
    } else if (mode == allocator_with_fit_mode::fit_mode::the_best_fit) {
        target_block = find_best_fit(needed_size);
    } else {
        target_block = find_worst_fit(needed_size);
    }

    if (target_block == nullptr) {
        throw std::bad_alloc();
    }

    remove(target_block);

    size_t current_block_size = get_block_size(target_block) + occupied_block_metadata_size;

    if (current_block_size >= needed_size + free_block_metadata_size + 8) {
        void* new_free_block = static_cast<char*>(target_block) + needed_size;

        get_forward(new_free_block) = get_forward(target_block);
        get_back(new_free_block) = target_block;

        if (get_forward(target_block) != nullptr) {
            get_back(get_forward(target_block)) = new_free_block;
        }
        get_forward(target_block) = new_free_block;

        set_color(new_free_block, block_color::BLACK);
        set_occupied(new_free_block, false);
        get_left(new_free_block) = get_right(new_free_block) = get_tree_parent(new_free_block) = nullptr;

        insert(new_free_block);
    }
    set_occupied(target_block, true);
    get_allocator_ptr(target_block) = this;

    return get_payload_ptr(target_block);
}


void allocator_red_black_tree::do_deallocate_sm(
    void *at)
{
    std::lock_guard<std::mutex> lock(get_mutex());

    void* block_ptr = static_cast<char*>(at) - occupied_block_metadata_size;

    void* start = _trusted_memory;
    void* end = static_cast<char*>(_trusted_memory) + get_allocator_size();

    if (at < start || at >= end) {
        throw std::logic_error("Pointer out of bounds");
    }

    if (get_allocator_ptr(block_ptr) != this) {
        throw std::logic_error("Pointer does not belong to this allocator");
    }

    if (!is_occupied(block_ptr)) {
        throw std::logic_error("Double free detected");
    }

    set_occupied(block_ptr, false);

    // слияние
    void* next_block = get_forward(block_ptr);
    if (next_block != nullptr && !is_occupied(next_block)) {
        remove(next_block);

        get_forward(block_ptr) = get_forward(next_block);

        if (get_forward(next_block) != nullptr) {
            get_back(get_forward(next_block)) = block_ptr;
        }
    }

    void* prev_block = get_back(block_ptr);
    if (prev_block != nullptr && !is_occupied(prev_block)) {
        remove(prev_block);

        get_forward(prev_block) = get_forward(block_ptr);
        
        if (get_forward(block_ptr) != nullptr) {
            get_back(get_forward(block_ptr)) = prev_block;
        }

        block_ptr = prev_block; 
    }

    insert(block_ptr);
}

void allocator_red_black_tree::set_fit_mode(allocator_with_fit_mode::fit_mode mode)
{
    if (_trusted_memory == nullptr) return;
    std::lock_guard<std::mutex> lock(get_mutex());
    get_fit_mode() = mode;
}

bool allocator_red_black_tree::do_is_equal(const std::pmr::memory_resource &other) const noexcept
{
    return this == &other;
}

std::vector<allocator_test_utils::block_info> allocator_red_black_tree::get_blocks_info() const
{
    std::lock_guard<std::mutex> lock(get_mutex());
    return get_blocks_info_inner();
}

std::vector<allocator_test_utils::block_info> allocator_red_black_tree::get_blocks_info_inner() const
{
    std::vector<block_info> result;
    for (auto it = begin(); it != end(); ++it) {
        void* block_ptr = *it;
        block_info info;
        info.block_size = get_block_size(block_ptr); 
        info.is_block_occupied = is_occupied(block_ptr);
        result.push_back(info);
    }
    return result;
}


allocator_red_black_tree::rb_iterator allocator_red_black_tree::begin() const noexcept
{
    return rb_iterator(_trusted_memory);
}

allocator_red_black_tree::rb_iterator allocator_red_black_tree::end() const noexcept
{
    return rb_iterator();
}


bool allocator_red_black_tree::rb_iterator::operator==(const allocator_red_black_tree::rb_iterator &other) const noexcept
{
    return this->_block_ptr == other._block_ptr;
}

bool allocator_red_black_tree::rb_iterator::operator!=(const allocator_red_black_tree::rb_iterator &other) const noexcept
{
    return !(*this == other);
}

allocator_red_black_tree::rb_iterator &allocator_red_black_tree::rb_iterator::operator++() & noexcept
{
    if (this->_block_ptr != nullptr) {
        this->_block_ptr = allocator_red_black_tree::get_forward(this->_block_ptr);
    }
    return *this;
}

allocator_red_black_tree::rb_iterator allocator_red_black_tree::rb_iterator::operator++(int n)
{
    rb_iterator temp = *this;

    ++(*this);

    return temp;
}

size_t allocator_red_black_tree::rb_iterator::size() const noexcept
{
    if (_block_ptr == nullptr || _trusted == nullptr) {
        return 0;
    }

    void* next = allocator_red_black_tree::get_forward(_block_ptr);
    size_t total_block_phys_size = 0;

    if (next != nullptr) {
        total_block_phys_size = static_cast<char*>(next) - static_cast<char*>(_block_ptr);
    } else {
        auto* meta = reinterpret_cast<GlobalMetadata*>(_trusted);

        void* end_of_arena = static_cast<char*>(_trusted) + meta->total_size;

        total_block_phys_size = static_cast<char*>(end_of_arena) - static_cast<char*>(_block_ptr);
    }

    return total_block_phys_size - allocator_red_black_tree::occupied_block_metadata_size;
}


void *allocator_red_black_tree::rb_iterator::operator*() const noexcept
{
    return this->_block_ptr;
}

allocator_red_black_tree::rb_iterator::rb_iterator()
{
    this->_block_ptr = nullptr;
    this->_trusted = nullptr;
}

allocator_red_black_tree::rb_iterator::rb_iterator(void *trusted)
{
    if (trusted == nullptr) {
        this->_trusted = nullptr;
        this->_block_ptr = nullptr;
    } else {
        this->_trusted = trusted;
        this->_block_ptr = static_cast<char*>(trusted) + sizeof(GlobalMetadata);
    }
}

bool allocator_red_black_tree::rb_iterator::occupied() const noexcept
{
    if (this->_block_ptr == nullptr) {
        return false;
    }
    return allocator_red_black_tree::is_occupied(this->_block_ptr);
}
