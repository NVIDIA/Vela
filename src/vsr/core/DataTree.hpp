// SPDX-FileCopyrightText: Copyright (c) 2024-2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "vsr/core/Any.hpp"
#include "vsr/core/DataPath.hpp"
#include "vsr/core/DataStream.hpp"
#include "vsr/core/DataTreeObserver.hpp"
#include "vsr/core/DataTreeText.hpp"
#include "vsr/core/Forest.hpp"
#include "vsr/core/Logging.hpp"
#include "vsr/core/TypeMacros.hpp"
// std
#include <algorithm>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vsr::core {

struct DataTree;

/*
 * The two serialized forms of a Data Tree, peers of one another: either can
 * be the carrier of a .vsr file (ADR 0039). Writers take the choice
 * explicitly and default to binary; readers detect it from the leading bytes
 * and take no argument.
 */
enum class Encoding
{
  Binary,
  Text
};

/*
 * Named node in a hierarchical tree that holds an Any value and an ordered
 * list of named child nodes; supports typed get/set helpers and tree traversal.
 *
 * Every mutation below produces a Signal on the tree's DataTreeObserver, if
 * one is installed. Ask a node for its path() to learn where in the tree it
 * lives; a DataPath is only built when asked for.
 *
 * A node name may not contain the DataPath separator. A name that contains one
 * is repaired rather than rejected (see DataPath.hpp), on creation and on
 * name-based lookup alike, so that the string used to append a node is the
 * string that finds it again.
 *
 * Example:
 *   DataNode &n = tree.root()["material"];
 *   n["roughness"] = 0.4f;
 *   float r = n.child("roughness")->getValueAs<float>();
 */
struct DataNode
{
  using Ptr = std::unique_ptr<DataNode>;
  using Ref = ForestNodeRef<DataNode::Ptr>;

  DataNode() = default;
  ~DataNode();

  VSR_DEFAULT_MOVEABLE(DataNode)

  DataNode(const DataNode &o);
  DataNode &operator=(const DataNode &o);

  const std::string &name() const;

  // Where this node lives in its tree. Built on demand, never cached: an
  // Observer that filters to a small subtree does not pay for the paths it
  // would discard.
  DataPath path() const;

  void reset(); // clear value and remove children

  // Setting values //

  template <typename T>
  DataNode &operator=(const T &v);

  void setValue(const Any &v);
  template <typename T>
  void setValue(const T &v);
  void setValue(anari::DataType type, const void *v);

  template <typename T>
  void setValueAsArray(const std::vector<T> &v);
  template <typename T>
  void setValueAsArray(const T *v, size_t numElements);
  void setValueAsArray(anari::DataType type, const void *v, size_t numElements);

  // An External Array's contents belong to the caller, so a DataTree cannot
  // observe them changing. Call signalExternalArrayChanged() after writing
  // through the pointer to keep an Observer correct.
  void setValueAsExternalArray(
      anari::DataType type, const void *v, size_t numElements);
  void signalExternalArrayChanged();

  void setValueObject(anari::DataType type, size_t idx);

  void clearValue(); // only clear value if present

  // Getting values //

  template <typename T>
  T getValueAs() const;
  template <typename T>
  T getValueOr(const T &alt) const;
  const Any &getValue() const;

  // NOTE: If getting ANARI_STRING, pass ptr to std::string
  bool getValue(anari::DataType type, void *ptr) const;

  template <typename T>
  void getValueAsArray(const T **ptr, size_t *size) const;
  void getValueAsArray(
      anari::DataType *type, const void **ptr, size_t *size) const;

  void getValueAsObjectIdx(anari::DataType *type, size_t *idx) const;

  bool holdsObjectIdx() const;
  bool holdsArray() const;
  bool holdsExternalArray() const; // cannot get mutable pointer to data
  anari::DataType arrayType() const;
  bool empty() const;
  bool isLeaf() const;

  // Access children //

  size_t numChildren() const;

  DataNode *child(std::string_view childName);
  const DataNode *child(const std::string_view childName) const;
  DataNode *child(size_t childIdx);
  const DataNode *child(size_t childIdx) const;
  DataNode &operator[](std::string_view childName);

  DataNode &append(std::string_view newChildName = "");
  void remove(std::string_view name);
  void remove(DataNode &childNode);

  // Algorithms //

  void traverse(std::function<bool(DataNode &n, int level)> &&fcn);
  void forall_children(std::function<void(DataNode &)> &&fcn);
  void foreach_child(std::function<void(DataNode &)> &&fcn);

  // Const counterparts, so that an Observer handed a doomed subtree by
  // signalNodeRemoved() can walk it before it is destroyed. Named rather than
  // overloaded, following Forest's own _const suffix: a generic lambda is
  // convertible to both signatures, and the overload it picked would be a
  // coin toss at every call site.
  void traverse_const(
      std::function<bool(const DataNode &n, int level)> &&fcn) const;
  void forall_children_const(std::function<void(const DataNode &)> &&fcn) const;
  void foreach_child_const(std::function<void(const DataNode &)> &&fcn) const;

  // Serialization //

  // A node serializes as the tree it roots, in the same format a whole
  // DataTree writes -- there is no separate subtree format, and either can be
  // read back into either. The node's own name and value are not part of it:
  // a node's identity comes from its position, and the position is the
  // destination's business, so a leaf writes an empty tree (ADR 0027).
  //
  // Reading replaces. The node's value and children are gone whether or not
  // the read succeeds; on a short or malformed read the node is left empty
  // and false is returned, so a caller never inherits a plausible-looking
  // subtree that is quietly missing its tail. Either way the node's contents
  // changed, so either way one signalSubtreeReplaced() is delivered.
  //
  // A node with no tree behind it writes an empty tree and refuses to read.
  //
  // Writing takes the Encoding explicitly and defaults to the Binary
  // Encoding, so no producer changes its output by accident. Reading detects
  // the Encoding from the leading bytes -- the Text Encoding header, or not
  // -- and never consults a file extension.
  bool write(std::vector<std::byte> &buffer,
      Encoding encoding = Encoding::Binary) const;
  bool read(const std::vector<std::byte> &buffer);

  bool save(const char *filename, Encoding encoding = Encoding::Binary) const;
  bool load(const char *filename);

  // The Text Encoding as a string, and read from one. The same ADR 0027
  // semantics and the same reader contract as the buffer methods apply. The
  // grammar is documented in DataTreeText.md.
  std::string toText() const;
  bool fromText(std::string_view text);

#ifndef VSR_DATA_TREE_TEST_MODE // allow access to self() in unit tests only (!)
 private:
#endif
  Ref self() const;
  Ref parent() const;

 private:
  friend struct DataTree;
  friend struct DataTreeTextCodec; // the Text Encoding reaches the same
                                   // silent mutation the binary loader uses

  DataNode(const std::string &name); // only Data[Node|Tree] can construct nodes

  // Mutation that no Observer can see is not offered publicly: a caller
  // handed a raw pointer into a node's storage can change an owned value
  // without a Signal. The loader reaches these through friendship.
  void *setValueAsArray(anari::DataType type, size_t numElements);
  template <typename T>
  void getValueAsArray(T **ptr, size_t *size);
  void getValueAsArray(anari::DataType *type, void **ptr, size_t *size);

  // Serialization helpers //

  bool saveImpl(DataWriter &writer) const;
  bool loadImpl(DataReader &reader);

  // The serialized form stores a leaf's Parent Path -- the NUL-separated chain
  // of its ancestors' names, relative to the node being written -- not a
  // DataPath. The two are deliberately distinct spellings of a location,
  // converted only here (ADR 0026).
  void writeDataNode(DataWriter &writer,
      const DataNode &node,
      const std::string &parentPath) const;

  // Signal helpers //

  DataTreeObserver *observer() const;
  void signalValueChanged() const;
  void signalValueCleared() const;
  void signalNodeAdded() const;
  void signalNodeRemoved() const;
  void signalSubtreeReplaced() const;

  // Mutation helpers that deliberately produce no Signal of their own, used
  // where a compound edit reports itself as one semantic event.
  void clearValueSilently();
  void removeChildren(); // signals one removal per direct child, not per node

  DataNode *parentNode() const; // nullptr at the root
  size_t ordinal() const; // position among siblings, for an Anonymous Node

  // Data members //

  struct NodeData
  {
    Ref self;
    DataTree *tree{nullptr};
    std::string name;
    bool anonymous{false};
    Any value;
    std::vector<uint8_t> arrayBytes;
    anari::DataType arrayType{ANARI_UNKNOWN};
    const void *externalArray{nullptr};
    size_t externalArraySize{0};
  } m_data;
};

using DataTreeVisitorEntryFunction =
    std::function<bool(DataNode &n, int level)>;
using DataTreeVisitorExitFunction = std::function<void(DataNode &n, int level)>;

/*
 * Non-copyable, non-movable tree of DataNode instances rooted at a single
 * unnamed root node; supports serialization and depth-first traversal.
 *
 * A tree notifies at most one DataTreeObserver of each semantic edit made to
 * it. A tree with no Observer installed costs one null test per edit, so the
 * archive and serialization paths that build trees in bulk are unaffected.
 *
 * Mutating a tree from inside a Signal is not supported, and neither is
 * touching a tree from more than one thread: like the rest of VSR, a DataTree
 * makes no thread-safety guarantee and callers synchronize.
 *
 * Example:
 *   DataTree tree;
 *   tree.setObserver(&myObserver);
 *   tree.root()["width"] = 1920;
 *   tree.root()["height"] = 1080;
 *   tree.traverse([](DataNode &n, int lvl){ return true; }, {});
 */
struct DataTree
{
  DataTree();
  ~DataTree();

  // Root node access //

  DataNode &root();
  const DataNode &root() const;

  // Addressing //

  // Resolve a DataPath back to the node it denotes, or nullptr when no such
  // node exists. Deliberately non-creating, unlike DataNode::operator[]: there
  // is no sane node for an ordinal segment to create, since nothing answers
  // what the eighth child of a three-child node should be.
  DataNode *node(const DataPath &path);
  const DataNode *node(const DataPath &path) const;

  // Change notification //

  // The Observer is registered non-owning, so it must outlive its
  // registration or be removed first -- a destroyed Observer left installed
  // is a dangling pointer the tree will call through. Installing a second
  // Observer replaces the first; pass nullptr to stop observing.
  void setObserver(DataTreeObserver *observer);
  DataTreeObserver *observer() const;

  // Bracket a run of edits that a consumer downstream of the Observer should
  // coalesce. Nesting is counted, so an inner bracket does not end an outer
  // one. Compound tree operations self-bracket when the number of Signals they
  // produce scales with the size of a tree -- DataNode copy-assignment does,
  // DataNode::reset() does not. Loading does neither: it collapses to a single
  // signalSubtreeReplaced().
  void beginUpdateBatch();
  void endUpdateBatch();

  // Traverse nodes //

  void traverse(DataTreeVisitorEntryFunction &&onNodeEntry,
      DataTreeVisitorExitFunction &&onNodeExit = {});
  void traverse(DataNode::Ref start,
      DataTreeVisitorEntryFunction &&onNodeEntry,
      DataTreeVisitorExitFunction &&onNodeExit = {});

  // Buffer I/O //

  // Every one of these is the root node's, spelled from the tree. A tree is
  // no longer the unit of serialization -- any node is -- so these forward to
  // root() and add nothing of their own. See DataNode's serialization block
  // for what they mean.

  bool write(std::vector<std::byte> &buffer,
      Encoding encoding = Encoding::Binary) const;
  bool read(const std::vector<std::byte> &buffer);

  // File I/O //

  bool save(const char *filename, Encoding encoding = Encoding::Binary) const;
  bool load(const char *filename);

  // String I/O //

  std::string toText() const;
  bool fromText(std::string_view text);

  // Visual inspection: the Text Encoding, written to stdout //

  void print() const;

  VSR_NOT_MOVEABLE(DataTree)
  VSR_NOT_COPYABLE(DataTree)

 private:
  friend struct DataNode;
  friend struct DataTreeTextCodec;

  // The Observer to signal right now, or nullptr when there is none or when
  // signals are being collapsed into one signalSubtreeReplaced().
  DataTreeObserver *activeObserver() const;

  Forest<std::unique_ptr<DataNode>> m_tree;
  DataTreeObserver *m_observer{nullptr};
  int m_updateBatchDepth{0};
  bool m_signalsSuppressed{false};
};

/*
 * Scoped DataTree update batch: brackets a run of edits so that a consumer
 * downstream of the Observer can coalesce the work they trigger, and ends the
 * bracket however the scope is left.
 *
 * Example:
 *   {
 *     DataTreeUpdateBatch batch(tree);
 *     for (auto &v : values)
 *       tree.root()[v.name] = v.value;
 *   }
 */
struct DataTreeUpdateBatch
{
  explicit DataTreeUpdateBatch(DataTree &tree);
  ~DataTreeUpdateBatch();

  VSR_NOT_COPYABLE(DataTreeUpdateBatch)
  VSR_NOT_MOVEABLE(DataTreeUpdateBatch)

 private:
  DataTree *m_tree{nullptr};
};

// Inlined definitions ////////////////////////////////////////////////////////

// Anonymous node names //

// The delimiters append() wraps a synthesized name in. Deliberately not the
// DataPath ordinal delimiters: the name a node carries is an opaque counter,
// and a DataPath spells the same node as an ordinal instead (ADR 0025).
constexpr char ANONYMOUS_NAME_OPEN = '<';
constexpr char ANONYMOUS_NAME_CLOSE = '>';

// The counter behind the '<n>' names append() synthesizes. It is process-wide
// because a name only has to be unique among its siblings and a global counter
// is the cheapest way to guarantee that -- but a name that came off disk was
// minted by some other process's counter, so the two supplies have to be
// reconciled or a load can hand this one a name that is already taken. Reading
// a subtree into a live tree makes that a routine event rather than a rarity,
// which is why the reconciliation exists (see reserveAnonymousNodeName).
inline int &anonymousNodeCounter()
{
  static int counter = 0;
  return counter;
}

// Claim a loaded '<n>' so the counter never mints it again. Without this, a
// later append("") can synthesize a name a loaded node already carries, and
// append() answers a name collision by returning the existing child -- so the
// caller asking for a new anonymous node would silently be handed an old one.
inline void reserveAnonymousNodeName(std::string_view name)
{
  if (!isDelimitedNumber(name, ANONYMOUS_NAME_OPEN, ANONYMOUS_NAME_CLOSE))
    return;

  const auto digits = name.substr(1, name.size() - 2);
  int value = 0;
  for (char c : digits) {
    // A name long enough to overflow is not one this counter minted, so there
    // is nothing to reserve against it.
    if (value > (INT_MAX - (c - '0')) / 10)
      return;
    value = value * 10 + (c - '0');
  }

  auto &counter = anonymousNodeCounter();
  if (value >= counter)
    counter = value + 1;
}

// DataNode //

inline DataNode::~DataNode() = default;

inline DataNode::DataNode(const DataNode &o) : m_data(o.m_data)
{
  m_data.self = {};
  m_data.tree = nullptr;
}

inline DataNode &DataNode::operator=(const DataNode &o)
{
  if (this == &o)
    return *this;

  auto selfRef = m_data.self;
  auto *tree = m_data.tree;
  const bool heldSomething = !empty();

  // Copying a subtree produces a Signal per node copied, so it brackets
  // itself: its Signal count scales with the size of the source tree.
  if (tree)
    tree->beginUpdateBatch();

  if (selfRef)
    removeChildren();

  // Copy-assignment copies a node's *value*; a node's identity comes from its
  // position in the tree, so the destination keeps its own name and anonymity
  // along with its self-reference and its tree. Taking the source's name
  // instead would re-key the node under a name its parent's child list was
  // never built with, and re-aim every DataPath already held for it.
  auto name = std::move(m_data.name);
  const bool anonymous = m_data.anonymous;
  m_data = o.m_data;
  m_data.self = selfRef;
  m_data.tree = tree;
  m_data.name = std::move(name);
  m_data.anonymous = anonymous;

  if (!empty())
    signalValueChanged();
  else if (heldSomething)
    signalValueCleared();

  if (selfRef) {
    for (size_t i = 0; i < o.numChildren(); ++i) {
      if (auto *child = o.child(i))
        append(child->m_data.anonymous ? "" : child->name()) = *child;
    }
  }

  if (tree)
    tree->endUpdateBatch();

  return *this;
}

inline const std::string &DataNode::name() const
{
  return m_data.name;
}

inline DataPath DataNode::path() const
{
  std::vector<const DataNode *> ancestry;
  for (const DataNode *n = this; n != nullptr; n = n->parentNode()) {
    auto ref = n->self();
    if (!ref || ref->isRoot())
      break;
    ancestry.push_back(n);
  }

  DataPath path;
  for (auto it = ancestry.rbegin(); it != ancestry.rend(); ++it) {
    const DataNode *n = *it;
    path =
        n->m_data.anonymous ? path.child(n->ordinal()) : path.child(n->name());
  }

  return path;
}

inline void DataNode::reset()
{
  removeChildren();
  clearValue();
}

template <typename T>
inline DataNode &DataNode::operator=(const T &v)
{
  setValue(Any(v));
  return *this;
}

template <>
inline DataNode &DataNode::operator=(const std::string &v)
{
  setValue(Any(v.c_str()));
  return *this;
}

inline void DataNode::setValue(const Any &v)
{
  removeChildren();
  clearValueSilently();
  m_data.value = v;
  signalValueChanged();
}

template <typename T>
inline void DataNode::setValue(const T &v)
{
  setValue(Any(v));
}

inline void DataNode::setValue(anari::DataType type, const void *v)
{
  setValue(Any(type, v));
}

template <typename T>
inline void DataNode::setValueAsArray(const std::vector<T> &v)
{
  setValueAsArray(v.data(), v.size());
}

template <typename T>
inline void DataNode::setValueAsArray(const T *v, size_t numElements)
{
  setValueAsArray(anari::ANARITypeFor<T>::value, v, numElements);
}

inline void DataNode::setValueAsArray(
    anari::DataType type, const void *v, size_t numElements)
{
  auto *ptr = setValueAsArray(type, numElements);
  std::memcpy(ptr, v, m_data.arrayBytes.size());
  signalValueChanged();
}

inline void *DataNode::setValueAsArray(anari::DataType type, size_t numElements)
{
  // Silent by design: the caller still has to fill the storage this returns,
  // so the value has not finished changing yet. Callers that hand the filled
  // array back through the public overload get the Signal there.
  removeChildren();
  clearValueSilently();
  m_data.arrayType = type;
  m_data.arrayBytes.resize(numElements * anari::sizeOf(type));
  return m_data.arrayBytes.data();
}

inline void DataNode::setValueAsExternalArray(
    anari::DataType type, const void *v, size_t numElements)
{
  removeChildren();
  clearValueSilently();
  m_data.arrayType = type;
  m_data.externalArray = v;
  m_data.externalArraySize = numElements * anari::sizeOf(type);
  signalValueChanged();
}

inline void DataNode::signalExternalArrayChanged()
{
  if (!holdsExternalArray()) {
    logWarning(
        "DataNode '%s' holds no External Array to signal a change for; the "
        "values a DataTree owns signal for themselves",
        m_data.name.c_str());
    return;
  }

  signalValueChanged();
}

inline void DataNode::setValueObject(anari::DataType type, size_t idx)
{
  setValue(Any(type, idx));
}

inline void DataNode::clearValue()
{
  const bool heldSomething = !empty();
  clearValueSilently();
  if (heldSomething)
    signalValueCleared();
}

inline void DataNode::clearValueSilently()
{
  m_data.value.reset();
  m_data.arrayBytes.clear();
  m_data.arrayType = ANARI_UNKNOWN;
  m_data.externalArray = nullptr;
  m_data.externalArraySize = 0;
}

template <typename T>
inline T DataNode::getValueAs() const
{
  return getValue().getAs<T>();
}

template <>
inline std::string DataNode::getValueAs() const
{
  return getValue().getString();
}

template <typename T>
inline T DataNode::getValueOr(const T &alt) const
{
  return getValue().getValueOr(alt);
}

template <>
inline std::string DataNode::getValueOr(const std::string &alt) const
{
  return getValue().is(ANARI_STRING) ? getValueAs<std::string>() : alt;
}

inline const Any &DataNode::getValue() const
{
  return m_data.value;
}

inline bool DataNode::getValue(anari::DataType type, void *ptr) const
{
  const bool invalidQueryType = type == ANARI_STRING_LIST
      || type == ANARI_DATA_TYPE_LIST || anari::isObject(type);

  if (invalidQueryType || !m_data.value.is(type))
    return false;
  else if (m_data.value.is(ANARI_STRING)) {
    *(std::string *)ptr = getValue().getCStr();
    return true;
  } else {
    std::memcpy(ptr, m_data.value.data(), anari::sizeOf(type));
    return true;
  }
}

template <typename T>
inline void DataNode::getValueAsArray(T **ptr, size_t *size)
{
  static_assert(!anari::isObject(anari::ANARITypeFor<T>::value),
      "getValueAsArray<T> does not work for ANARI object types");

  *ptr = nullptr;
  *size = 0;

  const bool compatible = holdsArray()
      && m_data.arrayType == anari::ANARITypeFor<T>::value
      && !m_data.arrayBytes.empty();

  if (compatible) {
    *ptr = (T *)m_data.arrayBytes.data();
    *size = m_data.arrayBytes.size() / anari::sizeOf(m_data.arrayType);
  }
}

template <typename T>
inline void DataNode::getValueAsArray(const T **ptr, size_t *size) const
{
  static_assert(!anari::isObject(anari::ANARITypeFor<T>::value),
      "getValueAsArray<T> does not work for ANARI object types");
  if (!holdsArray() || m_data.arrayType != anari::ANARITypeFor<T>::value) {
    *ptr = nullptr;
    *size = 0;
  } else {
    if (!m_data.arrayBytes.empty()) {
      *ptr = (const T *)m_data.arrayBytes.data();
      *size = m_data.arrayBytes.size() / anari::sizeOf(m_data.arrayType);
    } else {
      *ptr = (const T *)m_data.externalArray;
      *size = m_data.externalArraySize / anari::sizeOf(m_data.arrayType);
    }
  }
}

inline void DataNode::getValueAsArray(
    anari::DataType *type, void **ptr, size_t *size)
{
  *type = ANARI_UNKNOWN;
  *ptr = nullptr;
  *size = 0;

  if (holdsArray() && !m_data.arrayBytes.empty()) {
    *type = m_data.arrayType;
    *ptr = m_data.arrayBytes.data();
    *size = m_data.arrayBytes.size() / anari::sizeOf(m_data.arrayType);
  }
}

inline void DataNode::getValueAsArray(
    anari::DataType *type, const void **ptr, size_t *size) const
{
  *type = ANARI_UNKNOWN;
  *ptr = nullptr;
  *size = 0;

  if (holdsArray()) {
    *type = m_data.arrayType;
    if (!m_data.arrayBytes.empty()) {
      *ptr = m_data.arrayBytes.data();
      *size = m_data.arrayBytes.size() / anari::sizeOf(m_data.arrayType);
    } else {
      *ptr = m_data.externalArray;
      *size = m_data.externalArraySize / anari::sizeOf(m_data.arrayType);
    }
  }
}

inline void DataNode::getValueAsObjectIdx(
    anari::DataType *type, size_t *idx) const
{
  if (!holdsObjectIdx()) {
    *type = ANARI_UNKNOWN;
    *idx = INVALID_INDEX;
  } else {
    *type = m_data.value.type();
    *idx = m_data.value.getAsObjectIndex();
  }
}

inline bool DataNode::holdsObjectIdx() const
{
  return m_data.value.holdsObject();
}

inline bool DataNode::holdsArray() const
{
  return arrayType() != ANARI_UNKNOWN;
}

inline bool DataNode::holdsExternalArray() const
{
  return holdsArray() && m_data.externalArray != nullptr;
}

inline anari::DataType DataNode::arrayType() const
{
  return m_data.arrayType;
}

inline bool DataNode::empty() const
{
  return !m_data.value && !holdsArray();
}

inline bool DataNode::isLeaf() const
{
  return self()->isLeaf();
}

inline size_t DataNode::numChildren() const
{
  size_t num = 0;
  ::vsr::core::foreach_child(self(), [&](auto &n) { num++; });
  return num;
}

inline DataNode *DataNode::child(std::string_view childName)
{
  return const_cast<DataNode *>(std::as_const(*this).child(childName));
}

inline const DataNode *DataNode::child(std::string_view childName) const
{
  std::string sanitized;
  if (dataNodeNameNeedsSanitizing(childName)) {
    sanitized = sanitizeDataNodeName(childName);
    childName = sanitized;
  }
  auto n = find_first_child(
      self(), [&](DataNode::Ptr &cn) { return cn->name() == childName; });
  return n ? (**n).get() : nullptr;
}

inline DataNode &DataNode::operator[](std::string_view childName)
{
  auto *n = child(childName);
  return n ? *n : append(childName);
}

inline DataNode *DataNode::child(size_t childIdx)
{
  return const_cast<DataNode *>(std::as_const(*this).child(childIdx));
}

inline const DataNode *DataNode::child(size_t childIdx) const
{
  size_t i = 0;
  auto n = find_first_child(
      self(), [&](DataNode::Ptr &cn) { return i++ == childIdx; });
  return n ? (**n).get() : nullptr;
}

inline DataNode &DataNode::append(std::string_view newChildName)
{
  clearValue();

  std::string name = sanitizeDataNodeName(newChildName);

  // Anonymity is recorded on the node rather than inferred from its name: the
  // synthesized name is still what goes to disk, so nothing in the serialized
  // form or in name-based lookup moves. The name a node carries stays an
  // opaque counter, and a DataPath spells it as an ordinal instead (ADR 0025).
  const bool anonymous = name.empty();
  if (anonymous) {
    auto &counter = anonymousNodeCounter();
    name =
        ANONYMOUS_NAME_OPEN + std::to_string(counter++) + ANONYMOUS_NAME_CLOSE;
  }

  if (auto *c = child(name); c != nullptr)
    return *c;

  auto ref = self()->insert_last_child(DataNode::Ptr{new DataNode(name)});
  auto &newNode = ***ref;
  newNode.m_data.self = ref;
  newNode.m_data.tree = m_data.tree;
  newNode.m_data.anonymous = anonymous;
  newNode.signalNodeAdded();
  return newNode;
}

inline void DataNode::remove(std::string_view name)
{
  if (auto *c = child(name); c != nullptr)
    remove(*c);
}

inline void DataNode::remove(DataNode &childNode)
{
  // Signal first: an Observer given the node on its way out can still read it
  // and walk what is going away with it. Only a real child is announced, so
  // that a caller passing an unrelated node cannot fabricate a Signal.
  if (childNode.parentNode() == this)
    childNode.signalNodeRemoved();
  self()->container()->erase(childNode.self());
}

inline void DataNode::removeChildren()
{
  auto ref = self();
  if (!ref || ref->isLeaf())
    return;

  if (observer() != nullptr) {
    ::vsr::core::foreach_child(
        ref, [](DataNode::Ptr &cn) { cn->signalNodeRemoved(); });
  }

  ref->erase_subtree();
}

inline DataNode *DataNode::parentNode() const
{
  auto ref = self();
  auto parentRef = ref ? ref->parent() : Ref{};
  return parentRef ? (**parentRef).get() : nullptr;
}

inline size_t DataNode::ordinal() const
{
  auto ref = self();
  auto parentRef = ref ? ref->parent() : Ref{};
  if (!parentRef)
    return 0;

  size_t position = 0;
  find_first_child(parentRef, [&](DataNode::Ptr &cn) {
    if (cn.get() == this)
      return true;
    position++;
    return false;
  });

  return position;
}

inline void DataNode::traverse(
    std::function<bool(DataNode &n, int level)> &&fcn)
{
  self()->container()->traverse(
      self(), [&](auto &ref, int level) { return fcn(**ref, level); });
}

inline void DataNode::forall_children(std::function<void(DataNode &)> &&fcn)
{
  ::vsr::core::forall_children(self(), [&](auto &ref) { fcn(*ref); });
}

inline void DataNode::foreach_child(std::function<void(DataNode &)> &&fcn)
{
  ::vsr::core::foreach_child(self(), [&](auto &ref) { fcn(*ref); });
}

inline void DataNode::traverse_const(
    std::function<bool(const DataNode &n, int level)> &&fcn) const
{
  self()->container()->traverse_const(
      self(), [&](const auto &ref, int level) { return fcn(**ref, level); });
}

inline void DataNode::forall_children_const(
    std::function<void(const DataNode &)> &&fcn) const
{
  ::vsr::core::forall_children_const(
      self(), [&](const auto &ref) { fcn(*ref); });
}

inline void DataNode::foreach_child_const(
    std::function<void(const DataNode &)> &&fcn) const
{
  ::vsr::core::foreach_child_const(self(), [&](const auto &ref) { fcn(*ref); });
}

inline DataNode::Ref DataNode::self() const
{
  return m_data.self;
}

inline DataNode::Ref DataNode::parent() const
{
  return m_data.self->parent();
}

inline DataNode::DataNode(const std::string &name)
{
  m_data.name = name;
}

inline DataTreeObserver *DataNode::observer() const
{
  return m_data.tree ? m_data.tree->activeObserver() : nullptr;
}

inline void DataNode::signalValueChanged() const
{
  if (auto *o = observer(); o != nullptr)
    o->signalValueChanged(*this);
}

inline void DataNode::signalValueCleared() const
{
  if (auto *o = observer(); o != nullptr)
    o->signalValueCleared(*this);
}

inline void DataNode::signalNodeAdded() const
{
  if (auto *o = observer(); o != nullptr)
    o->signalNodeAdded(*this);
}

inline void DataNode::signalNodeRemoved() const
{
  if (auto *o = observer(); o != nullptr)
    o->signalNodeRemoved(*this);
}

inline void DataNode::signalSubtreeReplaced() const
{
  if (auto *o = observer(); o != nullptr)
    o->signalSubtreeReplaced(*this);
}

// DataNode serialization //

inline bool DataNode::save(const char *filename, Encoding encoding) const
{
  FileWriter writer(filename);
  if (!writer)
    return false;

  if (encoding == Encoding::Text) {
    const std::string text = toText();
    return writer.write(text.data(), sizeof(char), text.size()) == text.size();
  }

  return saveImpl(writer);
}

inline bool DataNode::write(
    std::vector<std::byte> &buffer, Encoding encoding) const
{
  if (encoding == Encoding::Text) {
    const std::string text = toText();
    const auto *begin = reinterpret_cast<const std::byte *>(text.data());
    buffer.assign(begin, begin + text.size());
    return true;
  }

  BufferWriter writer;
  bool res = saveImpl(writer);
  buffer = writer.take();
  return res;
}

inline bool DataNode::load(const char *filename)
{
  if (isDataTreeTextFile(filename))
    return DataTreeTextCodec::load(*this, filename);

  FileReader reader(filename);
  if (!reader)
    return false;
  return loadImpl(reader);
}

inline bool DataNode::read(const std::vector<std::byte> &buffer)
{
  const std::string_view leadingBytes(
      reinterpret_cast<const char *>(buffer.data()), buffer.size());
  if (isDataTreeText(leadingBytes))
    return fromText(leadingBytes);

  BufferReader reader(buffer);
  return loadImpl(reader);
}

inline std::string DataNode::toText() const
{
  std::string text;
  DataTreeTextCodec::write(*this, text);
  return text;
}

inline bool DataNode::fromText(std::string_view text)
{
  return DataTreeTextCodec::read(*this, text);
}

inline bool DataNode::saveImpl(DataWriter &writer) const
{
  // Level 0 is this node, and nothing about it is written: what goes out is
  // the tree it roots, so a detached node and a leaf alike write an empty one.
  auto ref = self();
  if (!ref) {
    const uint64_t numLeafNodes = 0;
    writer.write(&numLeafNodes, sizeof(uint64_t), 1);
    return true;
  }

  // Count + write number of leaf nodes //

  uint64_t numLeafNodes = 0;
  traverse_const([&](const DataNode &n, int level) {
    if (level != 0 && n.isLeaf())
      numLeafNodes++;
    return true;
  });

  writer.write(&numLeafNodes, sizeof(uint64_t), 1);

  // Traverse subtree and write nodes //

  // This is a Parent Path, not a DataPath: the chain of ancestor names between
  // this node and the leaf, with the leaf's own name written separately. The
  // file format is deliberately left byte-identical to what it was before Data
  // Paths existed (ADR 0026).
  std::string parentPath;
  parentPath.reserve(256);
  ref->container()->traverse_const(
      ref,
      [&](const auto &nodeRef, int level) {
        if (level == 0)
          return true;

        if (const auto &node = **nodeRef; nodeRef.isLeaf())
          writeDataNode(writer, node, parentPath);
        else {
          const auto &name = node.name();
          std::copy(name.begin(), name.end(), std::back_inserter(parentPath));
          parentPath.push_back('\0');
        }

        return true;
      },
      [&](const auto &nodeRef, int level) {
        if (level == 0)
          return;
        else if (level == 1) {
          parentPath.clear();
          return;
        }

        if (!nodeRef.isLeaf())
          parentPath.resize(
              parentPath.size() - ((*nodeRef)->name().size() + 1));
      });

  return true;
}

inline bool DataNode::loadImpl(DataReader &reader)
{
  // Reading fills a node's storage, which a node with no tree behind it does
  // not have: its self-reference is empty, so appending would dereference
  // nothing. Refusing is how a caller finds that out short of a crash.
  if (!self() || m_data.tree == nullptr)
    return false;

  auto splitNullSeparatedStrings =
      [](const char *buffer, size_t bufferSize) -> std::vector<std::string> {
    std::vector<std::string> result;
    for (size_t start = 0; start < bufferSize;) {
      size_t end = start;
      while (end < bufferSize && buffer[end] != '\0')
        ++end;
      if (end > start)
        result.emplace_back(buffer + start, end - start);
      start = end + 1;
    }

    return result;
  };

  // Files written before Anonymous Nodes carried a flag identify them only by
  // the shape of the name the writer synthesized, so the inference lives here
  // and nowhere else. A loaded name is also claimed against this process's
  // counter, so that a later append("") cannot mint a name already in use.
  auto appendLoadedNode = [](DataNode &parent,
                              const std::string &name) -> DataNode & {
    auto &node = parent.append(name);
    node.m_data.anonymous = isDelimitedNumber(
        node.name(), ANONYMOUS_NAME_OPEN, ANONYMOUS_NAME_CLOSE);
    if (node.m_data.anonymous)
      reserveAnonymousNodeName(node.name());
    return node;
  };

  /////////////////////////////////////////////////////////////////////////////

  auto &tree = *m_data.tree;

  // Reading is one semantic event, not thousands: the individual edits below
  // are collapsed into the single signalSubtreeReplaced() at the end.
  tree.m_signalsSuppressed = true;

  // Replace, not merge: what this node held is gone before the first byte is
  // decoded, so the node ends up holding exactly what was read and nothing it
  // happened to be carrying beforehand.
  clearValueSilently();
  self()->erase_subtree();

  // A short read means the rest of the subtree is not coming. Rather than
  // leave a plausible-looking tree that is quietly missing its tail, empty the
  // node again and say so; the Signal still goes out, because the node did
  // change. Rebuilding aside and swapping on success would preserve the old
  // contents instead -- the option to revisit if a failed read ever costs
  // enough to be worth a transient copy of the subtree.
  bool ok = true;
  auto readExactly = [&](void *ptr, size_t size, size_t count) {
    if (ok)
      ok = reader.read(ptr, size, count) == count;
    return ok;
  };

  // Sizes come off the wire unverified, so a corrupt length must not become a
  // giant allocation before the short read that would reject it: refuse any
  // length the reader cannot possibly satisfy before allocating for it. A
  // reader that cannot be sized is trusted to the short read.
  auto canRead = [&](uint64_t numBytes) {
    if (ok && numBytes > SIZE_MAX)
      ok = false;
    if (ok) {
      const auto remaining = reader.bytesRemaining();
      if (remaining && numBytes > *remaining)
        ok = false;
    }
    return ok;
  };

  auto finish = [&](bool succeeded) {
    if (!succeeded) {
      clearValueSilently();
      self()->erase_subtree();
    }
    tree.m_signalsSuppressed = false;
    signalSubtreeReplaced();
    return succeeded;
  };

  // Counts, sizes and object indices are 64 bit in the file, whatever the
  // platform's size_t is, so 32 and 64 bit builds read each other's files
  uint64_t numLeafNodes = 0;
  if (!readExactly(&numLeafNodes, sizeof(uint64_t), 1))
    return finish(false);

  for (uint64_t i = 0; i < numLeafNodes; i++) {
    uint64_t size = 0;

    // name
    if (!readExactly(&size, sizeof(uint64_t), 1) || !canRead(size))
      return finish(false);
    std::string name(size, '\0');
    if (!readExactly(name.data(), sizeof(char), size))
      return finish(false);

    // path
    if (!readExactly(&size, sizeof(uint64_t), 1) || !canRead(size))
      return finish(false);
    std::string fullPath(size, '\0');
    if (!readExactly(fullPath.data(), sizeof(char), size))
      return finish(false);

    // isArray
    uint8_t isArray = 0;
    if (!readExactly(&isArray, sizeof(uint8_t), 1))
      return finish(false);

    // type
    anari::DataType type = ANARI_UNKNOWN;
    if (!readExactly(&type, sizeof(anari::DataType), 1))
      return finish(false);

    // Create node //

    auto parentPath =
        splitNullSeparatedStrings(fullPath.c_str(), fullPath.size());

    DataNode *parentPtr = this;
    for (auto &loc : parentPath) {
      if (!loc.empty())
        parentPtr = &appendLoadedNode(*parentPtr, loc);
    }

    auto &node = appendLoadedNode(*parentPtr, name);

    // Read node value //

    if (isArray) {
      // array size + data
      if (!readExactly(&size, sizeof(uint64_t), 1))
        return finish(false);
      if (anari::isObject(type)) {
        // object indices, 64 bit each
        if (size > SIZE_MAX / sizeof(uint64_t)
            || !canRead(size * sizeof(uint64_t)))
          return finish(false);
        auto *indices = (size_t *)node.setValueAsArray(type, size_t(size));
        for (size_t j = 0; j < size; j++) {
          uint64_t idx = 0;
          if (!readExactly(&idx, sizeof(uint64_t), 1))
            return finish(false);
          indices[j] = size_t(idx);
        }
        continue;
      }
      const size_t elementSize = anari::sizeOf(type);
      if (elementSize != 0 && size > SIZE_MAX / elementSize)
        return finish(false);
      if (!canRead(size * elementSize))
        return finish(false);
      void *dataPtr = node.setValueAsArray(type, size_t(size));
      if (!readExactly(dataPtr, elementSize, size_t(size)))
        return finish(false);
    } else {
      if (anari::isObject(type)) {
        // (the invalid index, all ones, stays all ones in a size_t)
        uint64_t idx = UINT64_MAX;
        if (!readExactly(&idx, sizeof(uint64_t), 1))
          return finish(false);
        node.setValueObject(type, size_t(idx));
      } else if (type == ANARI_STRING) {
        if (!readExactly(&size, sizeof(uint64_t), 1) || !canRead(size))
          return finish(false);
        std::string str(size, '\0');
        if (!readExactly(str.data(), sizeof(char), size))
          return finish(false);
        node = str.c_str();
      } else if (type != ANARI_UNKNOWN) {
        constexpr int MAX_SIZE = 16 * sizeof(float);
        // A type too large to be one this writer emitted says the bytes are
        // not what they claim. That is a read failure like any other now that
        // there is a way to report one -- aborting the process over a corrupt
        // file was tolerable only while the victim was always a throwaway
        // tree, which reading into a live subtree it no longer is.
        if (anari::sizeOf(type) > MAX_SIZE) {
          logWarning(
              "[DataNode] type %s is too large to read when parsing DataTree",
              anari::toString(type));
          return finish(false);
        }

        uint8_t data[MAX_SIZE];
        if (!readExactly(data, anari::sizeOf(type), 1))
          return finish(false);
        node.setValue(type, (void *)data);
      }
    }
  }

  return finish(true);
}

inline void DataNode::writeDataNode(DataWriter &writer,
    const DataNode &node,
    const std::string &parentPath) const
{
  // (sizes and object indices are 64 bit in the file, see loadImpl(); the
  // invalid index, all ones, is all ones there, too)
  auto writeIndex = [&](size_t idx) {
    const uint64_t i = idx == SIZE_MAX ? UINT64_MAX : uint64_t(idx);
    writer.write(&i, sizeof(uint64_t), 1);
  };

  // name
  uint64_t size = node.name().size();
  writer.write(&size, sizeof(uint64_t), 1);
  writer.write(node.name().c_str(), sizeof(char), node.name().size());
  // parent path
  size = parentPath.size();
  writer.write(&size, sizeof(uint64_t), 1);
  writer.write(parentPath.c_str(), sizeof(char), parentPath.size());
  // isArray
  const uint8_t isArray = node.holdsArray();
  writer.write(&isArray, sizeof(uint8_t), 1);

  if (isArray) {
    // array info + data
    anari::DataType type = ANARI_UNKNOWN;
    const void *data = nullptr;
    size_t numElements = 0;
    node.getValueAsArray(&type, &data, &numElements);
    writer.write(&type, sizeof(anari::DataType), 1);
    size = numElements;
    writer.write(&size, sizeof(uint64_t), 1);
    if (anari::isObject(type)) {
      for (size_t j = 0; j < numElements; j++)
        writeIndex(((const size_t *)data)[j]);
    } else
      writer.write(data, sizeof(uint8_t), numElements * anari::sizeOf(type));
  } else {
    // value info + data
    auto &v = node.getValue();
    auto type = v.type();
    writer.write(&type, sizeof(anari::DataType), 1);
    if (anari::isObject(type)) {
      writeIndex(v.getAsObjectIndex());
    } else if (type == ANARI_STRING) {
      const char *data = v.getCStr();
      const size_t length = data ? std::strlen(data) : 0;
      size = length;
      writer.write(&size, sizeof(uint64_t), 1);
      writer.write(data, sizeof(char), length);
    } else if (type != ANARI_UNKNOWN) {
      writer.write(v.data(), anari::sizeOf(type), 1);
    }
  }
}

// DataTree //

inline DataTree::DataTree() : m_tree(DataNode::Ptr{new DataNode("<root>")})
{
  root().m_data.self = m_tree.root();
  root().m_data.tree = this;
}

inline DataTree::~DataTree() = default;

inline DataNode &DataTree::root()
{
  return ***m_tree.root();
}

inline const DataNode &DataTree::root() const
{
  return ***m_tree.root();
}

inline DataNode *DataTree::node(const DataPath &path)
{
  DataNode *current = &root();
  for (auto segment : path) {
    current = segment.isOrdinal() ? current->child(segment.ordinal())
                                  : current->child(segment.name());
    if (current == nullptr)
      return nullptr;
  }
  return current;
}

inline const DataNode *DataTree::node(const DataPath &path) const
{
  return const_cast<DataTree *>(this)->node(path);
}

inline void DataTree::setObserver(DataTreeObserver *observer)
{
  m_observer = observer;
}

inline DataTreeObserver *DataTree::observer() const
{
  return m_observer;
}

inline void DataTree::beginUpdateBatch()
{
  if (m_updateBatchDepth++ != 0)
    return;
  if (auto *o = activeObserver(); o != nullptr)
    o->signalUpdateBatchBegin();
}

inline void DataTree::endUpdateBatch()
{
  if (m_updateBatchDepth == 0 || --m_updateBatchDepth != 0)
    return;
  if (auto *o = activeObserver(); o != nullptr)
    o->signalUpdateBatchEnd();
}

inline DataTreeObserver *DataTree::activeObserver() const
{
  return m_signalsSuppressed ? nullptr : m_observer;
}

inline void DataTree::traverse(DataTreeVisitorEntryFunction &&onNodeEntry,
    DataTreeVisitorExitFunction &&onNodeExit)
{
  traverse(root().self(), std::move(onNodeEntry), std::move(onNodeExit));
}

inline void DataTree::traverse(DataNode::Ref start,
    DataTreeVisitorEntryFunction &&onNodeEntry,
    DataTreeVisitorExitFunction &&onNodeExit)
{
  // clang-format off
  m_tree.traverse(
      start,
      [&](auto &n, int l) { return onNodeEntry(**n, l); },
      [&](auto &n, int l) { if (onNodeExit) onNodeExit(**n, l); });
  // clang-format on
}

inline bool DataTree::save(const char *filename, Encoding encoding) const
{
  return root().save(filename, encoding);
}

inline bool DataTree::write(
    std::vector<std::byte> &buffer, Encoding encoding) const
{
  return root().write(buffer, encoding);
}

inline bool DataTree::load(const char *filename)
{
  return root().load(filename);
}

inline bool DataTree::read(const std::vector<std::byte> &buffer)
{
  return root().read(buffer);
}

inline std::string DataTree::toText() const
{
  return root().toText();
}

inline bool DataTree::fromText(std::string_view text)
{
  return root().fromText(text);
}

inline void DataTree::print() const
{
  // One human-facing representation, not two: the debug print is the Text
  // Encoding itself, so what is printed is what could be saved and loaded.
  const std::string text = toText();
  std::fwrite(text.data(), sizeof(char), text.size(), stdout);
}

// DataTreeUpdateBatch //

inline DataTreeUpdateBatch::DataTreeUpdateBatch(DataTree &tree) : m_tree(&tree)
{
  m_tree->beginUpdateBatch();
}

inline DataTreeUpdateBatch::~DataTreeUpdateBatch()
{
  m_tree->endUpdateBatch();
}

} // namespace vsr::core
