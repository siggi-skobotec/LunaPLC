/*
 * cXML.hpp
 *
 *  Created on: 27.05.2026
 *      Author: skoda
 */

#ifndef NSLUNAXML_CXML_HPP
#define NSLUNAXML_CXML_HPP

#include <cstdint>
#include <cstddef>

#include "cMemArena.hpp"

namespace nsLunaXML
{

/**
 * @brief Describes the logical type of an XML tree element.
 *
 * The simplified Luna XML parser distinguishes only between real XML elements
 * and text content nodes. XML attributes are converted into child nodes of type
 * Content.
 */
enum class ecElementType : uint8_t
{
    /**
     * @brief Regular XML element.
     *
     * This type represents an XML tag such as `<object>...</object>`.
     * XML elements may contain child elements and content nodes.
     */
    XmlElement,

    /**
     * @brief Text or attribute content.
     *
     * This type represents plain text inside an XML element or an attribute
     * value converted into a child node.
     */
    Content
};

/**
 * @brief Result code returned by the XML parser.
 *
 * The parser does not throw exceptions. All parser errors are reported using
 * this enum to keep the behavior deterministic and suitable for embedded
 * systems.
 */
enum class ecParseResult : uint8_t
{
    /**
     * @brief Parsing completed successfully.
     */
    Ok,

    /**
     * @brief The arena did not provide enough memory for another node.
     */
    OutOfMemory,

    /**
     * @brief The file ended before the current XML structure was complete.
     */
    UnexpectedEndOfFile,

    /**
     * @brief A tag end character was expected but not found.
     */
    ExpectedTagEnd,

    /**
     * @brief An XML element or attribute name was expected but not found.
     */
    ExpectedName,

    /**
     * @brief An equals sign was expected inside an attribute assignment.
     */
    ExpectedEquals,

    /**
     * @brief A quote character was expected for an attribute value.
     */
    ExpectedQuote,

    /**
     * @brief A closing tag did not match the currently open XML element.
     */
    ClosingTagMismatch
};

/**
 * @brief Single node inside the simplified Luna XML tree.
 *
 * A cElement object represents either a real XML element or a content node.
 * Nodes are arranged as an asymmetric tree using pointer links:
 *
 * - each node may have a mother element,
 * - each node may have a linked list of child nodes,
 * - each node may have a next sibling in the same child list.
 *
 * The class does not own the strings referenced by name or text. The parser
 * stores pointers directly into the original zero-terminated input buffer.
 *
 * @warning All pointers returned by this class remain valid only as long as
 *          the original XML input buffer and the arena memory remain valid.
 */
class cElement
{
private:
    /**
     * @brief Parent node of this element.
     *
     * This pointer is nullptr for the root node.
     */
    cElement* mother_element = nullptr;

    /**
     * @brief Next sibling element inside the parent's child list.
     */
    cElement* next_element_in_list = nullptr;

    /**
     * @brief First child node of this element.
     */
    cElement* child_core_node = nullptr;

    /**
     * @brief Last child node of this element.
     *
     * This pointer is used internally to append new child nodes in constant
     * time.
     */
    cElement* last_child_node = nullptr;

    /**
     * @brief Helper pointer used by the child iterator.
     *
     * The iterator state is intentionally stored inside the element to allow a
     * very small and allocation-free iteration interface.
     */
    cElement* next_child = nullptr;

public:
    /**
     * @brief Name of the XML element or generated content node.
     *
     * For XML elements this points to the tag name. For text nodes this may
     * point to an internal name such as "#text". For attribute nodes this points
     * to the attribute key.
     *
     * The string is not owned by this object.
     */
    char* name = nullptr;

    /**
     * @brief Text payload of a content node.
     *
     * This pointer is valid only for nodes of type Content. For regular XML
     * elements it is normally nullptr.
     *
     * The string is not owned by this object.
     */
    char* text = nullptr;

    /**
     * @brief Logical type of this node.
     */
    ecElementType type = ecElementType::XmlElement;

    /**
     * @brief Pointer to the beginning of the source line.
     *
     * This value is intended for diagnostics and error messages. It points into
     * the original input buffer.
     */
    char* line_beginning = nullptr;

    /**
     * @brief Source line number where this element begins.
     */
    uint16_t line_nr = 1;

public:
    /**
     * @brief Creates a new XML tree node.
     *
     * The constructor does not allocate memory and does not parse input data.
     * It only initializes the node fields. Tree construction is performed by
     * the parser.
     *
     * @param mother Parent element, or nullptr for the root node.
     * @param element_name Name of this element.
     * @param element_type Logical type of this element.
     * @param element_text Text payload for content nodes, or nullptr.
     * @param line_start Pointer to the beginning of the source line.
     * @param line_number Source line number.
     */
    cElement(
        cElement* mother,
        char* element_name,
        ecElementType element_type,
        char* element_text,
        char* line_start,
        uint16_t line_number
    );

    /**
     * @brief Appends a child node to this element.
     *
     * The child is inserted at the end of the child list. Existing children are
     * not modified except for the sibling pointer of the previous last child.
     *
     * @param child Child node to append. If nullptr, the call is ignored.
     */
    void append_child(cElement* child);

    /**
     * @brief Resets the internal child iterator.
     *
     * After calling this function, get_next_child() returns the first child of
     * this element on its next call.
     */
    void reset_child_iterator();

    /**
     * @brief Returns the next child from the internal child iterator.
     *
     * The iterator is advanced by one element. When the end of the child list is
     * reached, nullptr is returned.
     *
     * @return Next child node, or nullptr if no further child exists.
     */
    cElement* get_next_child();

    /**
     * @brief Finds the first direct child with the given name.
     *
     * Only direct children of this element are searched. Grandchildren and
     * deeper descendants are not inspected.
     *
     * If multiple children with the same name exist, the first one in insertion
     * order is returned.
     *
     * @param key Zero-terminated name to search for.
     * @return Matching child node, or nullptr if no matching child exists.
     */
    cElement* find_child_by_name(const char* key);

    /**
     * @brief Returns the first direct child of this element.
     *
     * This function does not modify the internal iterator state.
     *
     * @return First child node, or nullptr if this element has no children.
     */
    cElement* get_first_child() const;

    /**
     * @brief Returns the next sibling of this element.
     *
     * @return Next sibling node, or nullptr if this element is the last node in
     *         the list.
     */
    cElement* get_next_sibling() const;

    /**
     * @brief Returns the parent element of this node.
     *
     * @return Parent element, or nullptr if this node is the root node.
     */
    cElement* get_mother() const;
};

/**
 * @brief Parser for the simplified Luna XML format.
 *
 * The parser builds an asymmetric XML tree inside a caller-provided arena. It
 * does not allocate memory from the heap by itself.
 *
 * The parser works directly on the provided input buffer. During parsing, some
 * separator characters are replaced by zero terminators. This allows element
 * names and text values to be referenced without copying strings.
 *
 * Supported features:
 * - XML elements
 * - nested XML elements
 * - text content
 * - attributes converted into content child nodes
 * - self-closing tags
 * - XML declaration skipping
 * - XML comment skipping
 *
 * Unsupported features:
 * - namespaces with semantic validation
 * - entity decoding
 * - CDATA
 * - DTD
 * - schema validation
 * - mixed whitespace preservation
 *
 * @warning The input buffer is modified during parsing.
 */
class cParser
{
private:
    /**
     * @brief File name used as the name of the generated root node.
     *
     * The string is not owned by the parser.
     */
    char* filename = nullptr;

    /**
     * @brief Pointer to the complete XML input buffer.
     *
     * The buffer must be zero-terminated and writable.
     */
    char* file = nullptr;

    /**
     * @brief Current parser position inside the input buffer.
     */
    char* cursor = nullptr;

    /**
     * @brief Pointer to the beginning of the current source line.
     */
    char* line_beginning = nullptr;

    /**
     * @brief Current source line number.
     */
    uint16_t line_nr = 1;

    /**
     * @brief Arena used to allocate all XML tree nodes.
     */
    nsLuna_MemArena::cMemArena& arena;

    /**
     * @brief Internal name used for generated text nodes.
     */
    static constexpr char text_node_name[] = "#text";

public:
    /**
     * @brief Creates a parser for a writable XML input buffer.
     *
     * No parsing is performed by the constructor. Call parse() to build the XML
     * tree.
     *
     * @param filename_ Zero-terminated file name. Used as root node name.
     * @param file_ Zero-terminated writable XML input buffer.
     * @param arena_ Arena used to allocate all generated tree nodes.
     */
    cParser(char* filename_, char* file_, nsLuna_MemArena::cMemArena& arena_);

    /**
     * @brief Parses the XML input buffer and builds the tree.
     *
     * On success, root points to the generated root node. The root node itself
     * represents the file and contains the actual XML elements as children.
     *
     * @param root Output pointer for the generated root node.
     * @return Parser result code.
     */
    ecParseResult parse(cElement*& root);

private:
    /**
     * @brief Advances the parser cursor by one character.
     *
     * Line tracking information is updated when a newline character is crossed.
     */
    void advance();

    /**
     * @brief Skips whitespace at the current parser position.
     *
     * Whitespace includes space, tab, carriage return, and newline.
     */
    void skip_whitespace();

    /**
     * @brief Checks whether the current parser position starts with token.
     *
     * @param token Zero-terminated token to compare with the current position.
     * @return true if token matches at the current cursor position.
     * @return false otherwise.
     */
    bool starts_with(const char* token) const;

    /**
     * @brief Advances the parser until the given token has been consumed.
     *
     * This helper is used to skip XML comments and XML declarations.
     *
     * @param token Token that terminates the skipped section.
     * @return Ok if the token was found, otherwise UnexpectedEndOfFile.
     */
    ecParseResult skip_until(const char* token);

    /**
     * @brief Checks whether a character is valid inside a simplified XML name.
     *
     * This simplified parser accepts letters, digits, underscore, dash, colon,
     * and dot as name characters.
     *
     * @param c Character to check.
     * @return true if the character is accepted as part of a name.
     * @return false otherwise.
     */
    static bool is_name_char(char c);

    /**
     * @brief Parses an XML element at the current parser position.
     *
     * The current cursor position must point to an opening '<' character.
     * Parsed attributes are appended as content child nodes before regular
     * child nodes from the element body.
     *
     * @param parent Parent element receiving the parsed child element.
     * @return Parser result code.
     */
    ecParseResult parse_xml_element(cElement* parent);

    /**
     * @brief Parses a single XML attribute.
     *
     * The attribute is converted into a content node and appended to the given
     * element.
     *
     * Example:
     *
     * @code
     * <object value="x1" />
     * @endcode
     *
     * becomes logically equivalent to:
     *
     * @code
     * <object>
     *     <value>x1</value>
     * </object>
     * @endcode
     *
     * @param element Element receiving the generated attribute node.
     * @return Parser result code.
     */
    ecParseResult parse_attribute(cElement* element);

    /**
     * @brief Parses text content at the current parser position.
     *
     * The parsed text is appended to the parent as a content node. Leading and
     * trailing whitespace around the text is not preserved.
     *
     * @param parent Parent element receiving the generated text node.
     * @return Parser result code.
     */
    ecParseResult parse_text_node(cElement* parent);
};

} // namespace nsLunaXML

#endif // NSLUNAXML_CXML_HPP
