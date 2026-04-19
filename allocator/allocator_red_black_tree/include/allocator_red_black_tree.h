#ifndef MATH_PRACTICE_AND_OPERATING_SYSTEMS_ALLOCATOR_ALLOCATOR_RED_BLACK_TREE_H
#define MATH_PRACTICE_AND_OPERATING_SYSTEMS_ALLOCATOR_ALLOCATOR_RED_BLACK_TREE_H

#include <pp_allocator.h>
#include <allocator_test_utils.h>
#include <allocator_with_fit_mode.h>
#include <mutex>
#include <vector>
#include <memory_resource>

class allocator_red_black_tree final:
    public smart_mem_resource,
    public allocator_test_utils,
    public allocator_with_fit_mode
{
public: 
    enum class block_color : unsigned char { RED, BLACK };

    struct block_data {
        bool occupied : 4;
        block_color color : 4;
    };

    // Определяем типы ДО того, как они понадобятся в методах
    using logger_t = void; 

    struct GlobalMetadata {
        logger_t* log;
        std::pmr::memory_resource* parent_alloc; 
        allocator_with_fit_mode::fit_mode mode;
        size_t total_size;
        std::mutex mtx; 
        void* root;
    };

    struct free_block_header {
        block_data data;
        void* back;
        void* forward;
        void* left;
        void* right;
        void* tree_parent;
    };

    struct occupied_block_header {
        block_data data;
        void* back;
        void* forward;
        void* allocator_ptr;
    };

private:
    void *_trusted_memory;

    static constexpr size_t allocator_metadata_size = sizeof(GlobalMetadata);
    static constexpr size_t occupied_block_metadata_size = sizeof(occupied_block_header);
    static constexpr size_t free_block_metadata_size = sizeof(free_block_header);

private:
    // Статические методы для работы с узлами
    static void*& get_left(void* node);
    static void*& get_right(void* node);
    static void*& get_tree_parent(void* node);
    static void*& get_forward(void* node);
    static void*& get_back(void* node);
    static void*& get_allocator_ptr(void* node);
    static block_color get_color(void* node);
    static void set_color(void* node, block_color color);
    static bool is_occupied(void* node);
    static void set_occupied(void* node, bool occupied);

    // Вспомогательные методы экземпляра
    void*& get_allocator_root();
    GlobalMetadata* get_global_meta() const;
    logger_t* get_logger() const;
    std::pmr::memory_resource* get_parent_allocator() const;
    std::mutex& get_mutex() const;

    size_t get_allocator_size() const;
    allocator_with_fit_mode::fit_mode& get_fit_mode();
    size_t get_block_size(void* node) const;
    
    void* get_payload_ptr(void* node) const;
    void* get_block_from_payload(void* payload) const; 

    void* get_grandparent(void* node);
    void* get_uncle(void* node);
    void* get_sibling(void* node);
    bool is_black(void* node);
    bool is_red(void* node);

    void rotate_left(void* node);
    void rotate_right(void* node);
    void insert_fixup(void* node);
    void remove_fixup(void* node, void* parent);
    void transplant(void* u, void* v);
    void insert(void* block);
    void remove(void* block);

    void* find_first_fit(size_t size);
    void* find_best_fit(size_t size);
    void* find_worst_fit(size_t size);

public:
    ~allocator_red_black_tree() override;
    allocator_red_black_tree(allocator_red_black_tree const &other);
    allocator_red_black_tree &operator=(allocator_red_black_tree const &other);
    allocator_red_black_tree(allocator_red_black_tree &&other) noexcept;
    allocator_red_black_tree &operator=(allocator_red_black_tree &&other) noexcept;

    explicit allocator_red_black_tree(
            size_t space_size,
            std::pmr::memory_resource *parent_allocator = nullptr,
            allocator_with_fit_mode::fit_mode allocate_fit_mode = allocator_with_fit_mode::fit_mode::first_fit);

private:
    [[nodiscard]] void *do_allocate_sm(size_t size) override;
    void do_deallocate_sm(void *at) override;
    bool do_is_equal(const std::pmr::memory_resource&) const noexcept override;

    std::vector<allocator_test_utils::block_info> get_blocks_info() const override;
    void set_fit_mode(allocator_with_fit_mode::fit_mode mode) override;
    std::vector<allocator_test_utils::block_info> get_blocks_info_inner() const override;

    class rb_iterator {
        void* _block_ptr;
        void* _trusted;

    public:

        using iterator_category = std::forward_iterator_tag;
        using value_type = void*;
        using reference = void*&;
        using pointer = void**;
        using difference_type = ptrdiff_t;

        bool operator==(const rb_iterator&) const noexcept;

        bool operator!=(const rb_iterator&) const noexcept;

        rb_iterator& operator++() & noexcept;

        rb_iterator operator++(int n);

        size_t size() const noexcept;

        void* operator*() const noexcept;

        bool occupied() const noexcept;

        rb_iterator();

        rb_iterator(void* trusted);
    };

    friend class rb_iterator;

    rb_iterator begin() const noexcept;
    rb_iterator end() const noexcept;

};

#endif
