/*
 * cXML.cpp
 *
 *  Created on: 27.05.2026
 *      Author: skoda
 */


 #include "cXML.hpp"

 #include <cstring>

 namespace nsLunaXML
 {

 constexpr char cParser::text_node_name[];

 // -----------------------------------------------------------------------------
 // cElement
 // -----------------------------------------------------------------------------

 cElement::cElement(
     cElement* mother,
     char* element_name,
     ecElementType element_type,
     char* element_text,
     char* line_start,
     uint16_t line_number
 )
     : mother_element(mother),
       name(element_name),
       text(element_text),
       type(element_type),
       line_beginning(line_start),
       line_nr(line_number)
 {
 }

 void cElement::append_child(cElement* child)
 {
     if (child == nullptr)
     {
         return;
     }

     child->mother_element = this;
     child->next_element_in_list = nullptr;

     if (child_core_node == nullptr)
     {
         child_core_node = child;
         last_child_node = child;
     }
     else
     {
         last_child_node->next_element_in_list = child;
         last_child_node = child;
     }
 }

 void cElement::reset_child_iterator()
 {
     next_child = child_core_node;
 }

 cElement* cElement::get_next_child()
 {
     cElement* result = next_child;

     if (next_child != nullptr)
     {
         next_child = next_child->next_element_in_list;
     }

     return result;
 }

 cElement* cElement::find_child_by_name(const char* key)
 {
     if (key == nullptr)
     {
         return nullptr;
     }

     for (cElement* child = child_core_node;
          child != nullptr;
          child = child->next_element_in_list)
     {
         if ((child->name != nullptr) && (std::strcmp(child->name, key) == 0))
         {
             return child;
         }
     }

     return nullptr;
 }

 cElement* cElement::get_first_child() const
 {
     return child_core_node;
 }

 cElement* cElement::get_next_sibling() const
 {
     return next_element_in_list;
 }

 cElement* cElement::get_mother() const
 {
     return mother_element;
 }

 // -----------------------------------------------------------------------------
 // cParser
 // -----------------------------------------------------------------------------

 cParser::cParser(char* filename_, char* file_, nsLuna_MemArena::cMemArena& arena_)
     : filename(filename_),
       file(file_),
       cursor(file_),
       line_beginning(file_),
       arena(arena_)
 {
 }

 ecParseResult cParser::parse(cElement*& root)
 {
     root = nullptr;

     if ((filename == nullptr) || (file == nullptr))
     {
         return ecParseResult::UnexpectedEndOfFile;
     }

     cursor = file;
     line_beginning = file;
     line_nr = 1;

     root = arena.create<cElement>(
         nullptr,
         filename,
         ecElementType::XmlElement,
         nullptr,
         line_beginning,
         line_nr
     );

     if (root == nullptr)
     {
         return ecParseResult::OutOfMemory;
     }

     skip_whitespace();

     while (*cursor != '\0')
     {
         if (starts_with("<?"))
         {
             ecParseResult result = skip_until("?>");

             if (result != ecParseResult::Ok)
             {
                 return result;
             }

             skip_whitespace();
             continue;
         }

         if (starts_with("<!--"))
         {
             ecParseResult result = skip_until("-->");

             if (result != ecParseResult::Ok)
             {
                 return result;
             }

             skip_whitespace();
             continue;
         }

         if (*cursor == '<')
         {
             ecParseResult result = parse_xml_element(root);

             if (result != ecParseResult::Ok)
             {
                 return result;
             }
         }
         else
         {
             ecParseResult result = parse_text_node(root);

             if (result != ecParseResult::Ok)
             {
                 return result;
             }
         }

         skip_whitespace();
     }

     return ecParseResult::Ok;
 }

 void cParser::advance()
 {
     if (*cursor == '\0')
     {
         return;
     }

     if (*cursor == '\n')
     {
         ++line_nr;
         line_beginning = cursor + 1;
     }

     ++cursor;
 }

 void cParser::skip_whitespace()
 {
     while ((*cursor == ' ') ||
            (*cursor == '\t') ||
            (*cursor == '\r') ||
            (*cursor == '\n'))
     {
         advance();
     }
 }

 bool cParser::starts_with(const char* token) const
 {
     if (token == nullptr)
     {
         return false;
     }

     const size_t token_length = std::strlen(token);

     return std::strncmp(cursor, token, token_length) == 0;
 }

 ecParseResult cParser::skip_until(const char* token)
 {
     if (token == nullptr)
     {
         return ecParseResult::UnexpectedEndOfFile;
     }

     const size_t token_length = std::strlen(token);

     while (*cursor != '\0')
     {
         if (std::strncmp(cursor, token, token_length) == 0)
         {
             for (size_t i = 0; i < token_length; ++i)
             {
                 advance();
             }

             return ecParseResult::Ok;
         }

         advance();
     }

     return ecParseResult::UnexpectedEndOfFile;
 }

 bool cParser::is_name_char(char c)
 {
     return ((c >= 'a') && (c <= 'z')) ||
            ((c >= 'A') && (c <= 'Z')) ||
            ((c >= '0') && (c <= '9')) ||
            (c == '_') ||
            (c == '-') ||
            (c == ':') ||
            (c == '.');
 }

 ecParseResult cParser::parse_xml_element(cElement* parent)
 {
     if (parent == nullptr)
     {
         return ecParseResult::UnexpectedEndOfFile;
     }

     if (*cursor != '<')
     {
         return ecParseResult::ExpectedTagEnd;
     }

     char* element_line_beginning = line_beginning;
     const uint16_t element_line_nr = line_nr;

     advance(); // '<'

     if (*cursor == '/')
     {
         return ecParseResult::ExpectedName;
     }

     if (!is_name_char(*cursor))
     {
         return ecParseResult::ExpectedName;
     }

     char* name_begin = cursor;

     while (is_name_char(*cursor))
     {
         advance();
     }

     char* name_end = cursor;

     cElement* element = arena.create<cElement>(
         parent,
         name_begin,
         ecElementType::XmlElement,
         nullptr,
         element_line_beginning,
         element_line_nr
     );

     if (element == nullptr)
     {
         return ecParseResult::OutOfMemory;
     }

     parent->append_child(element);

     if (*name_end != '\0')
     {
         *name_end = '\0';
         ++cursor;
     }

     while (*cursor != '\0')
     {
         skip_whitespace();

         if (*cursor == '/')
         {
             advance();

             if (*cursor != '>')
             {
                 return ecParseResult::ExpectedTagEnd;
             }

             advance();
             return ecParseResult::Ok;
         }

         if (*cursor == '>')
         {
             advance();
             break;
         }

         ecParseResult result = parse_attribute(element);

         if (result != ecParseResult::Ok)
         {
             return result;
         }
     }

     while (*cursor != '\0')
     {
         skip_whitespace();

         if (starts_with("</"))
         {
             advance(); // '<'
             advance(); // '/'

             if (!is_name_char(*cursor))
             {
                 return ecParseResult::ExpectedName;
             }

             char* closing_name = cursor;

             while (is_name_char(*cursor))
             {
                 advance();
             }

             char* closing_name_end = cursor;

             if (*closing_name_end != '\0')
             {
                 *closing_name_end = '\0';
                 ++cursor;
             }

             skip_whitespace();

             if (*cursor != '>')
             {
                 return ecParseResult::ExpectedTagEnd;
             }

             advance();

             if (std::strcmp(element->name, closing_name) != 0)
             {
                 return ecParseResult::ClosingTagMismatch;
             }

             return ecParseResult::Ok;
         }

         if (starts_with("<!--"))
         {
             ecParseResult result = skip_until("-->");

             if (result != ecParseResult::Ok)
             {
                 return result;
             }

             continue;
         }

         if (starts_with("<?"))
         {
             ecParseResult result = skip_until("?>");

             if (result != ecParseResult::Ok)
             {
                 return result;
             }

             continue;
         }

         if (*cursor == '<')
         {
             ecParseResult result = parse_xml_element(element);

             if (result != ecParseResult::Ok)
             {
                 return result;
             }
         }
         else
         {
             ecParseResult result = parse_text_node(element);

             if (result != ecParseResult::Ok)
             {
                 return result;
             }
         }
     }

     return ecParseResult::UnexpectedEndOfFile;
 }

 ecParseResult cParser::parse_attribute(cElement* element)
 {
     if (element == nullptr)
     {
         return ecParseResult::UnexpectedEndOfFile;
     }

     skip_whitespace();

     char* attribute_line_beginning = line_beginning;
     const uint16_t attribute_line_nr = line_nr;

     if (!is_name_char(*cursor))
     {
         return ecParseResult::ExpectedName;
     }

     char* key_begin = cursor;

     while (is_name_char(*cursor))
     {
         advance();
     }

     char* key_end = cursor;

     if (*key_end != '\0')
     {
         *key_end = '\0';
         ++cursor;
     }

     skip_whitespace();

     if (*cursor != '=')
     {
         return ecParseResult::ExpectedEquals;
     }

     advance();
     skip_whitespace();

     if ((*cursor != '"') && (*cursor != '\''))
     {
         return ecParseResult::ExpectedQuote;
     }

     const char quote = *cursor;
     advance();

     char* value_begin = cursor;

     while ((*cursor != '\0') && (*cursor != quote))
     {
         advance();
     }

     if (*cursor == '\0')
     {
         return ecParseResult::UnexpectedEndOfFile;
     }

     *cursor = '\0';
     advance();

     cElement* attribute_node = arena.create<cElement>(
         element,
         key_begin,
         ecElementType::Content,
         value_begin,
         attribute_line_beginning,
         attribute_line_nr
     );

     if (attribute_node == nullptr)
     {
         return ecParseResult::OutOfMemory;
     }

     element->append_child(attribute_node);

     return ecParseResult::Ok;
 }

 ecParseResult cParser::parse_text_node(cElement* parent)
 {
     if (parent == nullptr)
     {
         return ecParseResult::UnexpectedEndOfFile;
     }

     skip_whitespace();

     char* text_begin = cursor;
     char* text_line_beginning = line_beginning;
     const uint16_t text_line_nr = line_nr;

     while ((*cursor != '\0') && (*cursor != '<'))
     {
         advance();
     }

     char* text_end = cursor;

     while ((text_end > text_begin) &&
            ((*(text_end - 1) == ' ') ||
             (*(text_end - 1) == '\t') ||
             (*(text_end - 1) == '\r') ||
             (*(text_end - 1) == '\n')))
     {
         --text_end;
     }

     if (text_end == text_begin)
     {
         return ecParseResult::Ok;
     }

     const char saved_character = *text_end;
     *text_end = '\0';

     cElement* text_node = arena.create<cElement>(
         parent,
         const_cast<char*>(text_node_name),
         ecElementType::Content,
         text_begin,
         text_line_beginning,
         text_line_nr
     );

     if (text_node == nullptr)
     {
         *text_end = saved_character;
         return ecParseResult::OutOfMemory;
     }

     parent->append_child(text_node);

     return ecParseResult::Ok;
 }

 } // namespace nsLunaXML

